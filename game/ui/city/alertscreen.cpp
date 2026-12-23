#include "game/ui/city/alertscreen.h"
#include "forms/form.h"
#include "forms/graphic.h"
#include "forms/label.h"
#include "forms/ui.h"
#include "framework/configfile.h"
#include "framework/event.h"
#include "framework/framework.h"
#include "framework/keycodes.h"
#include "game/state/city/agentmission.h"
#include "game/state/city/building.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gameevent.h"
#include "game/state/gamestate.h"
#include "game/state/shared/organisation.h"
#include "game/ui/base/vequipscreen.h"
#include "game/ui/components/agentassignment.h"
#include "game/ui/general/aequipscreen.h"
#include "game/ui/general/messagebox.h"
#include "library/strings_format.h"

namespace OpenApoc
{

AlertScreen::AlertScreen(sp<GameState> state, sp<Building> building,
                         std::function<void(bool)> onClose)
    : Stage(), menuform(ui().getForm("city/alert")), state(state), building(building),
      onClose(onClose)
{
	menuform->findControlTyped<Label>("TEXT_FUNDS")->setText(state->getPlayerBalance());
	menuform->findControlTyped<Label>("TEXT_OWNER_NAME")->setText(building->owner->name);
	menuform->findControlTyped<Label>("TEXT_BUILDING_FUNCTION")->setText(building->function->name);
}

AlertScreen::~AlertScreen() = default;

void AlertScreen::begin()
{
	auto agentAssignmentPlaceholder = menuform->findControlTyped<Graphic>("AGENT_ASSIGNMENT");
	agentAssignment = menuform->createChild<AgentAssignment>(state);
	agentAssignment->init(ui().getForm("city/agentassignment"),
	                      agentAssignmentPlaceholder->Location, agentAssignmentPlaceholder->Size);
	agentAssignment->setLocation();
}

void AlertScreen::pause() {}

void AlertScreen::resume() {}

void AlertScreen::finish() {}

void AlertScreen::eventOccurred(Event *e)
{
	menuform->eventOccured(e);
	if (menuform->eventIsWithin(e))
	{
		return;
	}

	if (e->type() == EVENT_KEY_DOWN)
	{
		if (e->keyboard().KeyCode == SDLK_ESCAPE || e->keyboard().KeyCode == SDLK_RETURN ||
		    e->keyboard().KeyCode == SDLK_KP_ENTER)
		{
			menuform->findControl("BUTTON_QUIT")->click();
			return;
		}
	}

	if (e->type() == EVENT_FORM_INTERACTION && e->forms().EventFlag == FormEventType::ButtonClick)
	{
		if (e->forms().RaisedBy->Name == "BUTTON_EXTERMINATE")
		{
			if (agentAssignment->getSelectedAgents().empty())
			{
				fw().stageQueueCommand(
				    {StageCmd::Command::PUSH,
				     mksp<MessageBox>(tr("No Agents Selected"),
				                      tr("You need to select the agents you want to "
				                         "become active within the building."),
				                      MessageBox::ButtonOptions::Ok)});
				return;
			}

			// reset the investigator counter as it may be non-zero because of a previous
			// investigation
			building->pendingInvestigatorCount = 0;

			// send a vehicle fleet
			for (auto &vehicle : agentAssignment->getSelectedVehicles())
			{

				vehicle->wasAlreadyAtTgtBuilding = false;

				// check if vehicle already at tgt building
				if (Building::getId(*state, vehicle->currentBuilding)
				        .compare(Building::getId(*state, this->building)) == 0)
				{
					vehicle->wasAlreadyAtTgtBuilding = true;
				}
				++building->pendingInvestigatorCount;
				vehicle->setMission(*state, VehicleMission::investigateBuilding(
				                                *state, *vehicle, {state.get(), building}));
			}

			// send agents on foot
			bool useTaxi = config().getBool("OpenApoc.NewFeature.AllowSoldierTaxiUse");
			for (auto &agent : agentAssignment->getSelectedAgents())
			{
				if (!agent->currentVehicle)
				{
					++building->pendingInvestigatorCount;
					agent->setMission(*state,
					                  AgentMission::investigateBuilding(
					                      *state, *agent, {state.get(), building}, false, useTaxi));
				}
			}

			if (onClose)
			{
				onClose(true);
			}
			fw().stageQueueCommand({StageCmd::Command::POP});
			return;
		}
		if (e->forms().RaisedBy->Name == "BUTTON_EQUIPAGENT")
		{
			if (agentAssignment->currentAgent)
			{
				fw().stageQueueCommand(
				    {StageCmd::Command::PUSH,
				     mksp<AEquipScreen>(this->state, agentAssignment->currentAgent)});
			}
			return;
		}
		if (e->forms().RaisedBy->Name == "BUTTON_EQUIPVEHICLE")
		{
			if (agentAssignment->currentVehicle)
			{
				auto equipScreen = mksp<VEquipScreen>(this->state);
				equipScreen->setSelectedVehicle(agentAssignment->currentVehicle);
				fw().stageQueueCommand({StageCmd::Command::PUSH, equipScreen});
			}
			return;
		}
		if (e->forms().RaisedBy->Name == "BUTTON_QUIT")
		{
			if (onClose)
			{
				onClose(false);
			}
			fw().stageQueueCommand({StageCmd::Command::POP});
			return;
		}
	}

	if (e->type() == EVENT_GAME_STATE)
	{
		auto gameEvent = dynamic_cast<GameEvent *>(e);
		switch (gameEvent->type)
		{
			// Let the user know the Investigation can not be commenced without a Vehicle
			case GameEventType::AgentUnableToReach:
				fw().stageQueueCommand(
				    {StageCmd::Command::PUSH,
				     mksp<MessageBox>(tr("Unable to Reach"),
				                      tr("The Agent is unable to reach the Target Building by "
				                         "Foot. Canceling Mission!"),
				                      MessageBox::ButtonOptions::Ok)});
				break;
		}
	}
}

void AlertScreen::update() { menuform->update(); }

void AlertScreen::render()
{
	fw().stageGetPrevious(this->shared_from_this())->render();
	menuform->preRender();
	menuform->render();
}

bool AlertScreen::isTransition() { return false; }

}; // namespace OpenApoc
