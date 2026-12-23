// Connects campaign loading, site choice and the detached starting base editor.
#include "game/ui/general/startingbasescreen.h"
#include "forms/form.h"
#include "forms/graphicbutton.h"
#include "forms/label.h"
#include "forms/listbox.h"
#include "forms/scrollbar.h"
#include "forms/textbutton.h"
#include "forms/ui.h"
#include "framework/event.h"
#include "framework/framework.h"
#include "framework/keycodes.h"
#include "framework/renderer.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/facility.h"
#include "game/state/city/startingbaselayout.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/baselayout.h"
#include "game/ui/components/basegraphics.h"
#include "game/ui/general/loadingscreen.h"
#include "game/ui/general/messagebox.h"
#include "game/ui/tileview/cityview.h"
#include "library/strings_format.h"
#include <algorithm>
#include <exception>
#include <optional>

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

struct StartingBaseSite
{
	StateRef<Building> building;
	std::optional<decltype(GameState::rng)> rngAfterSelection;
};

StartingBaseSite previewRandomSite(GameState &state)
{
	const auto previousRng = state.rng;
	auto building = state.pickStartingBaseBuilding();
	const auto rngAfterSelection = state.rng;
	// Browsing a randomly chosen layout must leave the campaign RNG untouched.
	state.rng = previousRng;
	return {building, rngAfterSelection};
}

sp<Stage> finishNewGame(sp<GameState> state, StartingBaseSite site, const StartingBasePlan *plan)
{
	// Move only the confirmed plan to the loading task.
	const auto confirmed = plan ? std::optional<StartingBasePlan>(*plan) : std::nullopt;
	return loadNewGame(
	    [state, site, confirmed]
	    {
		    const auto previousRng = state->rng;
		    if (site.rngAfterSelection)
		    {
			    state->rng = *site.rngAfterSelection;
		    }
		    const bool started = site.building.id.empty()
		                             ? state->fillPlayerStartingProperty()
		                             : state->fillPlayerStartingProperty(
		                                   site.building.id, confirmed ? &*confirmed : nullptr);
		    if (!started)
		    {
			    state->rng = previousRng;
			    return false;
		    }
		    state->fillOrgStartingProperty();
		    return true;
	    },
	    [state] { return mksp<CityView>(state); });
}

sp<Label> addRow(ListBox &list, const UString &id, const UString &text)
{
	auto row = mksp<Label>(text, ui().getFont("smalfont"));
	row->Name = id;
	row->Size.y = list.ItemSize;
	row->TextVAlign = VerticalAlignment::Centre;
	list.addItem(row);
	return row;
}

class StartingBaseScreen : public Stage
{
  protected:
	sp<Form> form;
	bool leaving = false;

	explicit StartingBaseScreen(const UString &formId) : form(ui().getForm(formId))
	{
		LogAssert(form);
		// Form attributes store literal text. Translate the captions of these screens.
		for (const auto &control : form->Controls)
		{
			if (auto button = std::dynamic_pointer_cast<TextButton>(control))
			{
				button->setText(tr(button->getText()));
			}
			else if (auto label = std::dynamic_pointer_cast<Label>(control);
			         label && !label->getText().empty())
			{
				label->setText(tr(label->getText()));
			}
		}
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
	sp<Control> grid;
	sp<GameState> state;
	StartingBaseSite site;
	StartingBaseLayout layout;
	Base preview;
	bool returnToLocation;
	sp<ListBox> roomList;
	sp<TextButton> startButton;
	sp<Label> status;
	std::map<UString, sp<Label>> roomRows;
	StateRef<FacilityType> selected;
	Vec2<int> mouse{-1, -1};

	Vec2<int> gridOrigin() const { return grid->getLocationOnScreen(); }

	bool overGrid() const
	{
		auto pos = mouse - gridOrigin();
		return pos.x >= 0 && pos.y >= 0 && pos.x < gridSize && pos.y < gridSize;
	}

	void refresh()
	{
		// These sprites represent a preview only. Neither Base nor Facility is registered.
		preview.facilities.clear();
		auto addSprite = [&](const UString &id, Vec2<int> pos)
		{
			auto room = mksp<Facility>(StateRef<FacilityType>{state.get(), id});
			room->pos = pos;
			preview.facilities.push_back(std::move(room));
		};
		const auto lift = state->facility_types.find(Base::ACCESS_LIFT_ID);
		if (lift != state->facility_types.end() && lift->second &&
		    Base::fitsInCorridors(preview.corridors, site.building->base_layout->baseLift,
		                          lift->second->size))
		{
			addSprite(Base::ACCESS_LIFT_ID, site.building->base_layout->baseLift);
		}
		for (const auto &[id, pos] : layout.getPlan())
		{
			addSprite(id, pos);
		}
		unsigned total = 0;
		for (const auto &[id, row] : roomRows)
		{
			const auto count = layout.getRemaining().at(id);
			const StateRef<FacilityType> type{state.get(), id};
			row->setText(format(tr("{0} x{1}"), tr(type->name), count));
			total += count;
		}
		startButton->Enabled = layout.complete();
		if (!layout.isValid())
		{
			status->setText(tr("Could not fit the starting facilities."));
		}
		else
		{
			status->setText(startButton->Enabled ? tr("Ready to start")
			                                     : format(tr("Facilities remaining: {0}"), total));
		}
	}

	void select(const UString &id)
	{
		selected = {state.get(), id};
		roomList->setSelected(id.empty() ? nullptr : roomRows.at(id));
	}

	void start()
	{
		if (!layout.complete())
		{
			return;
		}
		leaving = true;
		auto loading = finishNewGame(state, site, &layout.getPlan());
		if (returnToLocation)
		{
			fw().stageQueueCommand({StageCmd::Command::POP});
		}
		fw().stageQueueCommand({StageCmd::Command::REPLACE, loading});
	}

  public:
	StartingBaseEditor(sp<GameState> state, StartingBaseSite site, bool returnToLocation)
	    : StartingBaseScreen("startingbaselayout"), state(state), site(site),
	      layout(*state, *site.building->base_layout), returnToLocation(returnToLocation)
	{
		grid = form->findControl("GRID");
		LogAssert(grid);
		preview.corridors = layout.getCorridors();
		auto buildingLabel = form->findControlTyped<Label>("BUILDING");
		const bool showBuilding = !site.rngAfterSelection;
		buildingLabel->setVisible(showBuilding);
		if (showBuilding)
		{
			buildingLabel->setText(tr(site.building->name));
		}
		roomList = form->findControlTyped<ListBox>("ROOMS");
		for (const auto &[id, count] : layout.getRemaining())
		{
			roomRows.emplace(id, addRow(*roomList, id, ""));
		}
		status = form->findControlTyped<Label>("STATUS");
		startButton = form->findControlTyped<TextButton>("START");
		form->findControlTyped<TextButton>("AUTO")->Enabled = layout.isValid();
		refresh();
	}

	void begin() override
	{
		StartingBaseScreen::begin();
		LogAssert(roomList->scroller);
		const bool needsScroll =
		    roomList->scroller->getMaximum() > roomList->scroller->getMinimum();
		form->findControl("ROOMS_SCROLL_UP")->setVisible(needsScroll);
		form->findControl("ROOMS_SCROLL_DOWN")->setVisible(needsScroll);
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
				auto type = layout.remove(tile);
				if (!type.empty())
				{
					select(type);
					refresh();
				}
			}
			else if (Event::isPressed(e->mouse().Button, Event::MouseButton::Left) && selected)
			{
				if (layout.place(selected.id, tile))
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
			layout.reset();
			select({});
			refresh();
		}
		else if (name == "AUTO")
		{
			const bool placed = layout.autoPlace();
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
		BaseGraphics::renderBase(origin, preview);
		if (selected && overGrid() && layout.getRemaining().at(selected.id) > 0)
		{
			const auto tile = (mouse - origin) / tileSize;
			const auto pos = origin + tile * tileSize;
			const bool valid = layout.canPlace(selected.id, tile);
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

class StartingBaseLocationScreen : public StartingBaseScreen
{
  private:
	sp<GameState> state;
	sp<ListBox> buildings;
	sp<GraphicButton> scrollUp;
	sp<GraphicButton> scrollDown;
	bool customLayout;
	StartingBaseSite randomSite;

  public:
	StartingBaseLocationScreen(sp<GameState> state, bool customLayout)
	    : StartingBaseScreen("startingbaselocation"), state(state), customLayout(customLayout)
	{
		buildings = form->findControlTyped<ListBox>("BUILDINGS");
		scrollUp = form->findControlTyped<GraphicButton>("BUILDINGS_SCROLL_UP");
		scrollDown = form->findControlTyped<GraphicButton>("BUILDINGS_SCROLL_DOWN");
		LogAssert(buildings && buildings->scroller && scrollUp && scrollDown);
		addRow(*buildings, "", tr("Random"));
		std::vector<std::pair<UString, UString>> sites;
		for (const auto &site : state->getStartingBaseBuildings())
		{
			sites.emplace_back(tr(site->name), site.id);
		}
		std::sort(sites.begin(), sites.end());
		for (const auto &[name, id] : sites)
		{
			addRow(*buildings, id, name);
		}
		form->findControlTyped<Label>("STATUS")->setVisible(sites.empty());
		form->findControlTyped<TextButton>("CONTINUE")->Enabled = !sites.empty();
	}

	void begin() override
	{
		StartingBaseScreen::begin();
		const bool needsScroll =
		    buildings->scroller->getMaximum() > buildings->scroller->getMinimum();
		scrollUp->setVisible(needsScroll);
		scrollDown->setVisible(needsScroll);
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
		const auto &name = e->forms().RaisedBy->Name;
		if (name == "BACK")
		{
			back();
		}
		else if (name == "CONTINUE")
		{
			auto row = buildings->getSelectedItem();
			if (!row)
			{
				return;
			}
			const auto id = row->Name;
			if (!customLayout)
			{
				leaving = true;
				fw().stageQueueCommand(
				    {StageCmd::Command::REPLACE,
				     finishNewGame(state, {{state.get(), id}, std::nullopt}, nullptr)});
				return;
			}
			StartingBaseSite site{{state.get(), id}, std::nullopt};
			if (id.empty())
			{
				if (!randomSite.building)
				{
					randomSite = previewRandomSite(*state);
				}
				site = randomSite;
			}
			if (site.building)
			{
				leaving = true;
				fw().stageQueueCommand(
				    {StageCmd::Command::PUSH, mksp<StartingBaseEditor>(state, site, true)});
			}
		}
	}
};

} // namespace

sp<Stage> makeNewGameLoadingScreen(sp<GameState> state, bool chooseLocation, bool customLayout)
{
	auto site = mksp<StartingBaseSite>();
	return loadNewGame(
	    [state, chooseLocation, customLayout, site]
	    {
		    state->loadMods();
		    state->startGame();
		    state->initState();
		    if (chooseLocation)
		    {
			    return true;
		    }
		    if (customLayout)
		    {
			    *site = previewRandomSite(*state);
			    return static_cast<bool>(site->building);
		    }
		    if (!state->fillPlayerStartingProperty())
		    {
			    return false;
		    }
		    state->fillOrgStartingProperty();
		    return true;
	    },
	    [state, chooseLocation, customLayout, site]() -> sp<Stage>
	    {
		    if (chooseLocation)
		    {
			    return mksp<StartingBaseLocationScreen>(state, customLayout);
		    }
		    if (customLayout)
		    {
			    return mksp<StartingBaseEditor>(state, *site, false);
		    }
		    return mksp<CityView>(state);
	    });
}

} // namespace OpenApoc
