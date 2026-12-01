// Connects campaign loading, site choice and the detached starting base editor.
#include "game/ui/general/startingbasescreen.h"
#include "forms/form.h"
#include "forms/label.h"
#include "forms/listbox.h"
#include "forms/textbutton.h"
#include "forms/ui.h"
#include "framework/event.h"
#include "framework/framework.h"
#include "framework/keycodes.h"
#include "framework/renderer.h"
#include "game/state/city/building.h"
#include "game/state/city/startingbaselayout.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/baselayout.h"
#include "game/ui/components/basegraphics.h"
#include "game/ui/general/loadingscreen.h"
#include "game/ui/general/messagebox.h"
#include "game/ui/tileview/cityview.h"
#include "library/strings_format.h"
#include <algorithm>
#include <array>
#include <exception>
#include <random>

namespace OpenApoc
{
namespace
{

// Run state changes off the UI thread, then create the next stage on the UI thread.
sp<Stage> loadNewGame(std::function<bool()> prepare, std::function<sp<Stage>()> nextScreen)
{
	auto success = mksp<bool>(false);
	auto task =
	    fw().threadPoolEnqueue([prepare = std::move(prepare), success] { *success = prepare(); });
	return mksp<LoadingScreen>(nullptr, task,
	                           [task, success, nextScreen = std::move(nextScreen)]() -> sp<Stage>
	                           {
		                           try
		                           {
			                           task.get();
			                           if (*success)
			                           {
				                           return nextScreen();
			                           }
		                           }
		                           catch (const std::exception &e)
		                           {
			                           LogError("Failed to prepare a new campaign: {0}", e.what());
		                           }
		                           return mksp<MessageBox>(
		                               tr("New Game"),
		                               tr("Could not start the campaign. See the log for details."),
		                               MessageBox::ButtonOptions::Ok);
	                           });
}

sp<Label> addLabel(Form &form, const UString &text, Vec2<int> pos, Vec2<int> size)
{
	auto label = form.createChild<Label>(text, ui().getFont("smalfont"));
	label->Location = pos;
	label->Size = size;
	label->TextVAlign = VerticalAlignment::Centre;
	return label;
}

sp<TextButton> addButton(Form &form, const UString &name, const UString &text, Vec2<int> pos,
                         Vec2<int> size)
{
	auto button = form.createChild<TextButton>(text, ui().getFont("smalfont"));
	button->Name = name;
	button->Location = pos;
	button->Size = size;
	button->RenderStyle = TextButton::ButtonRenderStyle::Bevel;
	return button;
}

// The two planner screens share the same stack and cancellation behaviour.
class StartingBaseScreen : public Stage
{
  protected:
	sp<Form> form = mksp<Form>();
	bool leaving = false;

	StartingBaseScreen(Vec2<int> size)
	{
		form->Size = size;
		form->BackgroundColour = {48, 48, 52};
		form->align(HorizontalAlignment::Centre, VerticalAlignment::Centre);
	}

	void back()
	{
		leaving = true;
		fw().stageQueueCommand({StageCmd::Command::POP});
	}

  public:
	void begin() override { form->update(); }
	void pause() override {}
	void resume() override { leaving = false; }
	void finish() override {}
	void update() override { form->update(); }
	void render() override { form->render(); }
	bool isTransition() override { return false; }
};

class StartingBaseEditor : public StartingBaseScreen
{
  private:
	static constexpr int tileSize = BaseGraphics::TILE_SIZE;
	static constexpr int gridSize = Base::SIZE * tileSize;
	const Vec2<int> gridOffset{16, 76};
	sp<GameState> state;
	StateRef<Building> building;
	sp<StartingBaseLayout> layout;
	sp<ListBox> roomList;
	sp<TextButton> startButton;
	sp<Label> status;
	std::map<UString, sp<Label>> roomRows;
	StateRef<FacilityType> selected;
	Vec2<int> mouse{-1, -1};

	Vec2<int> gridOrigin() const { return form->getLocationOnScreen() + gridOffset; }

	bool overGrid() const
	{
		auto pos = mouse - gridOrigin();
		return pos.x >= 0 && pos.y >= 0 && pos.x < gridSize && pos.y < gridSize;
	}

	// Show the remaining allocation and allow campaign start only for a complete plan.
	void refresh()
	{
		unsigned total = 0;
		for (const auto &[id, row] : roomRows)
		{
			const auto count = layout->getRemaining().at(id);
			const StateRef<FacilityType> type{state.get(), id};
			row->setText(format(tr("{0} x{1}"), tr(type->name), count));
			total += count;
		}
		startButton->Enabled = layout->complete();
		status->setText(startButton->Enabled ? tr("Ready to start")
		                                     : format(tr("Facilities remaining: {0}"), total));
	}

	void select(StateRef<FacilityType> type)
	{
		selected = type;
		roomList->setSelected(type ? roomRows.at(type.id) : nullptr);
	}

	// Finalize the plan before either the player or the city organisations receive property.
	void start()
	{
		if (!layout->complete())
		{
			return;
		}
		leaving = true;
		auto loading = loadNewGame(
		    [state = state, building = building, layout = layout]
		    {
			    if (!state->fillPlayerStartingProperty(building, *layout))
			    {
				    LogError("Could not apply the starting base layout for {0}", building.id);
				    return false;
			    }
			    LogInfo("Confirmed custom starting base in {0}", building.id);
			    state->fillOrgStartingProperty();
			    return true;
		    },
		    [state = state] { return mksp<CityView>(state); });
		// Remove the editor and replace the location screen, leaving the same stack
		// as a standard new game. No active screen reads state during finalization.
		fw().stageQueueCommand({StageCmd::Command::POP});
		fw().stageQueueCommand({StageCmd::Command::REPLACE, loading});
	}

  public:
	StartingBaseEditor(sp<GameState> state, StateRef<Building> building)
	    : StartingBaseScreen({568, 402}), state(state), building(building),
	      layout(mksp<StartingBaseLayout>(*state, *building->base_layout))
	{
		addLabel(*form, tr("Plan Your Starting Base"), {16, 8}, {536, 22});
		addLabel(*form, tr(building->name), {16, 30}, {536, 20});
		addLabel(*form, tr("Left-click to place a facility. Right-click to pick one up."), {16, 50},
		         {536, 20});
		addLabel(*form, tr("Starting Facilities"), {288, 76}, {264, 22});
		roomList = form->createChild<ListBox>();
		roomList->Location = {288, 98};
		roomList->Size = {264, 234};
		roomList->ItemSize = 20;
		roomList->AutoSelect = false;
		roomList->HoverColour = {148, 148, 148};
		roomList->SelectedColour = {236, 228, 172};
		for (const auto &[id, count] : layout->getRemaining())
		{
			if (count == 0)
			{
				continue;
			}
			auto row = mksp<Label>("", ui().getFont("smalfont"));
			row->Name = id;
			row->Size = {248, 20};
			row->TextVAlign = VerticalAlignment::Centre;
			roomList->addItem(row);
			roomRows.emplace(id, row);
		}
		status = addLabel(*form, "", {16, 336}, {536, 24});
		addButton(*form, "BACK", tr("Back"), {16, 366}, {98, 26});
		addButton(*form, "RESET", tr("Reset"), {134, 366}, {110, 26});
		addButton(*form, "AUTO", tr("Auto Layout"), {264, 366}, {134, 26});
		startButton = addButton(*form, "START", tr("Start Game"), {418, 366}, {134, 26});
		refresh();
	}

	void eventOccurred(Event *e) override
	{
		if (leaving)
		{
			return;
		}
		form->eventOccured(e);
		if (e->type() == EVENT_KEY_DOWN && e->keyboard().KeyCode == SDLK_ESCAPE)
		{
			back();
			return;
		}
		if (e->type() == EVENT_MOUSE_MOVE || e->type() == EVENT_MOUSE_DOWN)
		{
			mouse = {e->mouse().X, e->mouse().Y};
		}
		if (e->type() == EVENT_MOUSE_DOWN && overGrid())
		{
			auto tile = (mouse - gridOrigin()) / tileSize;
			if (Event::isPressed(e->mouse().Button, Event::MouseButton::Right))
			{
				auto type = layout->remove(tile);
				if (type)
				{
					select(type);
					refresh();
				}
			}
			else if (Event::isPressed(e->mouse().Button, Event::MouseButton::Left) && selected)
			{
				if (layout->place(selected, tile))
				{
					refresh();
				}
				else
				{
					status->setText(tr("Cannot place that facility here."));
				}
			}
			return;
		}
		if (e->type() != EVENT_FORM_INTERACTION)
		{
			return;
		}
		if (e->forms().EventFlag == FormEventType::ListBoxChangeSelected &&
		    e->forms().RaisedBy == roomList)
		{
			auto row = roomList->getSelectedItem();
			if (row)
			{
				selected = {state.get(), row->Name};
			}
			return;
		}
		if (e->forms().EventFlag != FormEventType::ButtonClick)
		{
			return;
		}
		const auto &name = e->forms().RaisedBy->Name;
		if (name == "BACK")
		{
			back();
		}
		else if (name == "RESET")
		{
			layout->reset();
			select({});
			refresh();
		}
		else if (name == "AUTO")
		{
			const bool placed = layout->autoPlace();
			select({});
			refresh();
			if (!placed)
			{
				status->setText(tr("Could not fit the starting facilities."));
			}
		}
		else if (name == "START")
		{
			start();
		}
	}

	void render() override
	{
		StartingBaseScreen::render();
		const auto origin = gridOrigin();
		BaseGraphics::renderBase(origin, layout->getPreview());
		if (selected && overGrid() && layout->getRemaining().at(selected.id) > 0)
		{
			const auto tile = (mouse - origin) / tileSize;
			const auto pos = origin + tile * tileSize;
			const bool valid = layout->canPlace(selected, tile);
			if (valid)
			{
				fw().renderer->drawTinted(selected->sprite, pos, Colour{255, 255, 255, 160});
			}
			const Vec2<int> size{std::min(selected->size, Base::SIZE - tile.x) * tileSize,
			                     std::min(selected->size, Base::SIZE - tile.y) * tileSize};
			fw().renderer->drawRect(pos, size, valid ? Colour{114, 226, 130} : Colour{235, 97, 97});
		}
	}
};

using StartingBaseSites = std::vector<StateRef<Building>>;

class StartingBaseLocationScreen : public StartingBaseScreen
{
  private:
	struct Location
	{
		sp<TextButton> button;
		StartingBaseSites sites;
	};
	sp<GameState> state;
	std::array<Location, 3> locations;

  public:
	// Group eligible sites by choice. Random draws from the full list.
	StartingBaseLocationScreen(sp<GameState> state, const StartingBaseSites &sites)
	    : StartingBaseScreen({396, 222}), state(state)
	{
		addLabel(*form, tr("Choose Your Starting Base Location"), {16, 12}, {364, 24})->TextHAlign =
		    HorizontalAlignment::Centre;
		const std::array<const char *, 3> functions{"BUILDINGFUNCTION_SLUMS",
		                                            "BUILDINGFUNCTION_WAREHOUSE", nullptr};
		const std::array<UString, 3> labels{tr("Slums"), tr("Warehouses"), tr("Random")};
		for (size_t i = 0; i < locations.size(); ++i)
		{
			auto &location = locations[i];
			for (const auto &site : sites)
			{
				if (!functions[i] || site->function.id == functions[i])
				{
					location.sites.push_back(site);
				}
			}
			location.button = addButton(*form, "LOCATION", labels[i],
			                            {88, 46 + static_cast<int>(i) * 32}, {220, 26});
			location.button->Enabled = !location.sites.empty();
		}
		if (sites.empty())
		{
			addLabel(*form, tr("No building can fit the starting facilities."), {16, 144},
			         {364, 34})
			    ->TextHAlign = HorizontalAlignment::Centre;
		}
		addButton(*form, "BACK", tr("Back"), {148, 184}, {100, 26});
	}

	void eventOccurred(Event *e) override
	{
		if (leaving)
		{
			return;
		}
		form->eventOccured(e);
		if (e->type() == EVENT_KEY_DOWN && e->keyboard().KeyCode == SDLK_ESCAPE)
		{
			back();
			return;
		}
		if (e->type() != EVENT_FORM_INTERACTION ||
		    e->forms().EventFlag != FormEventType::ButtonClick)
		{
			return;
		}
		if (e->forms().RaisedBy->Name == "BACK")
		{
			back();
			return;
		}
		for (const auto &location : locations)
		{
			if (e->forms().RaisedBy != location.button || location.sites.empty())
			{
				continue;
			}
			std::uniform_int_distribution<int> pick(0, static_cast<int>(location.sites.size()) - 1);
			auto building = location.sites[pick(state->rng)];
			LogInfo("Selected custom starting base in {0} ({1})", building.id,
			        building->function.id);
			leaving = true;
			fw().stageQueueCommand(
			    {StageCmd::Command::PUSH, mksp<StartingBaseEditor>(state, building)});
			return;
		}
	}
};

} // namespace

sp<Stage> makeNewGameLoadingScreen(sp<GameState> state, bool customStartingBase)
{
	auto sites = mksp<StartingBaseSites>();
	return loadNewGame(
	    [state, customStartingBase, sites]
	    {
		    state->loadMods();
		    state->startGame();
		    state->initState();
		    if (customStartingBase)
		    {
			    // Buildings can share a grid. Run the search once for each layout ID.
			    std::map<UString, bool> fits;
			    for (const auto &building : state->getStartingBaseBuildings())
			    {
				    auto [entry, inserted] = fits.emplace(building->base_layout.id, false);
				    if (inserted)
				    {
					    StartingBaseLayout layout(*state, *building->base_layout);
					    entry->second = layout.autoPlace();
					    if (!entry->second)
					    {
						    LogWarning("Starting facilities do not fit in layout {0}",
						               entry->first);
					    }
				    }
				    if (entry->second)
				    {
					    sites->push_back(building);
				    }
			    }
			    LogInfo("Custom starting base: difficulty {0}, {1} eligible buildings",
			            state->difficulty, sites->size());
			    return true;
		    }
		    if (!state->fillPlayerStartingProperty())
		    {
			    return false;
		    }
		    state->fillOrgStartingProperty();
		    return true;
	    },
	    [state, customStartingBase, sites]() -> sp<Stage>
	    {
		    if (customStartingBase)
		    {
			    return mksp<StartingBaseLocationScreen>(state, *sites);
		    }
		    return mksp<CityView>(state);
	    });
}

} // namespace OpenApoc
