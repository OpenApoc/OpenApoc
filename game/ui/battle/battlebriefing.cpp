#include "game/ui/battle/battlebriefing.h"
#include "forms/form.h"
#include "forms/graphic.h"
#include "forms/graphicbutton.h"
#include "forms/label.h"
#include "forms/ui.h"
#include "framework/data.h"
#include "framework/event.h"
#include "framework/framework.h"
#include "framework/keycodes.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/gamestate.h"
#include "game/ui/battle/battleprestart.h"
#include "game/ui/tileview/battleview.h"

namespace OpenApoc
{

namespace
{
// The original's briefing pictures by briefing index (doc/battle-briefings-spec.md 2)
const std::vector<UString> briefingPictures = {
    "brief",   "brief2",  "brief4",  "brief4",  "brief5",  "alienm6", "alienm10", "alienm4",
    "alienm1", "alienm9", "alienm8", "alienm3", "alienm2", "alienm7", "alienm5",  "alienm1",
    "alienm5", "alienm1", "alienm5", "brief2",  "brief3",  "brief4",  "brief4"};
// The alien building functions in the original's order: briefing 5 + function
const std::vector<UString> alienFunctions = {
    "Incubator Chamber",   "Spawning Chamber",        "Food Chamber", "Megapod Chamber",
    "Sleeping Chamber",    "Organic Factory",         "Alien Farm",   "Control Chamber",
    "Maintenance Factory", "Dimension Gate Generator"};
constexpr int BRIEFING_INVESTIGATION = 0;
constexpr int BRIEFING_RAID = 1;
constexpr int BRIEFING_ALIEN_BASE_ATTACK = 2;
constexpr int BRIEFING_ALIEN_LAST_BASE_ATTACK = 3;
constexpr int BRIEFING_ALIEN_BUILDING = 5;
constexpr int BRIEFING_UFO = 20;
constexpr int BRIEFING_HOSTILE_BASE_ATTACK = 21;
constexpr int BRIEFING_HOSTILE_LAST_BASE_ATTACK = 22;
} // namespace

BattleBriefing::BattleBriefing(sp<GameState> state, StateRef<Organisation> targetOrg,
                               UString location, bool isBuilding, bool isRaid,
                               std::shared_future<void> gameStateTask)
    : Stage(), menuform(ui().getForm("battle/briefing")), loading_task(std::move(gameStateTask)),
      state(state)
{
	menuform->findControlTyped<Label>("TEXT_DATE")
	    ->setText(format("{0}  {1}", state->gameTime.getLongDateString(),
	                     state->gameTime.getShortTimeString()));

	// The original's choice of briefing (doc/battle-briefings-spec.md 2)
	int briefing = BRIEFING_UFO;
	UString baseName;
	if (isBuilding)
	{
		auto building = StateRef<Building>(&*state, location);
		if (building->base && building->owner == state->getPlayer())
		{
			const bool lastBase = state->player_bases.size() == 1;
			if (targetOrg == state->getAliens())
			{
				briefing = lastBase ? BRIEFING_ALIEN_LAST_BASE_ATTACK : BRIEFING_ALIEN_BASE_ATTACK;
			}
			else
			{
				briefing =
				    lastBase ? BRIEFING_HOSTILE_LAST_BASE_ATTACK : BRIEFING_HOSTILE_BASE_ATTACK;
			}
			baseName = building->base->name;
		}
		else if (building->city.id == "CITYMAP_ALIEN")
		{
			auto it =
			    std::find(alienFunctions.begin(), alienFunctions.end(), building->function->name);
			briefing = BRIEFING_ALIEN_BUILDING + (int)(it - alienFunctions.begin());
			if (it == alienFunctions.end())
			{
				LogWarning("Unknown alien building function \"{0}\"", building->function->name);
				briefing = BRIEFING_ALIEN_BUILDING;
			}
		}
		else
		{
			briefing = isRaid ? BRIEFING_RAID : BRIEFING_INVESTIGATION;
		}
	}

	menuform->findControlTyped<Graphic>("BRIEFING_IMAGE")
	    ->setImage(
	        fw().data->loadImage(format("xcom3/tacdata/{0}.pcx", briefingPictures[briefing])));
	if (briefing < (int)state->briefingTitles.size() && briefing < (int)state->briefingTexts.size())
	{
		menuform->findControlTyped<Label>("TITLE")->setText(state->briefingTitles[briefing]);
		menuform->findControlTyped<Label>("TEXT_BRIEFING")->setText(state->briefingTexts[briefing]);
	}
	else
	{
		LogWarning("No briefing {0} in the game data", briefing);
		menuform->findControlTyped<Label>("TITLE")->setText(tr("MISSION BRIEFING"));
	}
	// Base attacks name the base, and the text starts lower
	if (!baseName.empty())
	{
		menuform->findControlTyped<Label>("TEXT_BASE")->setText(baseName);
		auto text = menuform->findControlTyped<Label>("TEXT_BRIEFING");
		text->Location.y += 32;
	}

	menuform->findControlTyped<GraphicButton>("BUTTON_REAL_TIME")->setVisible(false);
	menuform->findControlTyped<GraphicButton>("BUTTON_TURN_BASED")->setVisible(false);

	menuform->findControlTyped<GraphicButton>("BUTTON_REAL_TIME")
	    ->addCallback(FormEventType::ButtonClick,
	                  [this](Event *)
	                  {
		                  this->state->current_battle->setMode(Battle::Mode::RealTime);
		                  fw().stageQueueCommand(
		                      {StageCmd::Command::REPLACEALL, mksp<BattlePreStart>(this->state)});
	                  });

	menuform->findControlTyped<GraphicButton>("BUTTON_TURN_BASED")
	    ->addCallback(FormEventType::ButtonClick,
	                  [this](Event *)
	                  {
		                  this->state->current_battle->setMode(Battle::Mode::TurnBased);
		                  fw().stageQueueCommand(
		                      {StageCmd::Command::REPLACEALL, mksp<BattlePreStart>(this->state)});
	                  });
}

void BattleBriefing::begin() {}

void BattleBriefing::pause() {}

void BattleBriefing::resume() {}

void BattleBriefing::finish() {}

void BattleBriefing::eventOccurred(Event *e)
{
	menuform->eventOccured(e);
	if (e->type() == EVENT_KEY_DOWN)
	{
		if (e->keyboard().KeyCode == SDLK_RETURN || e->keyboard().KeyCode == SDLK_KP_ENTER)
		{
			menuform->findControl("BUTTON_REAL_TIME")->click();
			return;
		}
		if (e->keyboard().KeyCode == SDLK_SPACE)
		{
			menuform->findControl("BUTTON_TURN_BASED")->click();
			return;
		}
	}
}

void BattleBriefing::update()
{
	menuform->update();

	auto status = this->loading_task.wait_for(std::chrono::seconds(0));
	switch (status)
	{
		case std::future_status::ready:
		{
			menuform->findControlTyped<GraphicButton>("BUTTON_REAL_TIME")->setVisible(true);
			menuform->findControlTyped<GraphicButton>("BUTTON_TURN_BASED")->setVisible(true);
		}
			return;
		default:
			// Not yet finished
			return;
	}
}

void BattleBriefing::render()
{
	menuform->render();
	// FIXME: Draw "loading" in the bottom ?
}

bool BattleBriefing::isTransition() { return false; }

}; // namespace OpenApoc
