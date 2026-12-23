// City messages as in the original (doc/city-messages-spec.md)
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/city/vequipment.h"
#include "game/state/gameevent.h"
#include "game/state/gamestate.h"
#include "game/state/message.h"
#include "game/state/rules/aequipmenttype.h"
#include "game/state/shared/aequipment.h"
#include "game/state/shared/agent.h"
#include <iostream>

using namespace OpenApoc;

namespace
{

UString commonName;
UString gamestateName;
bool failed = false;

void check(bool condition, const UString &what)
{
	if (!condition)
	{
		LogError("FAILED: {0}", what);
		failed = true;
	}
}

sp<GameState> prepare()
{
	auto state = mksp<GameState>();
	if (!state->loadGame(commonName) || !state->loadGame(gamestateName))
	{
		LogError("Failed to load the game state");
		exit(EXIT_FAILURE);
	}
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();
	return state;
}

// Long texts are split after the last space that keeps a line under 55 characters
void checkSplit()
{
	auto lines = EventMessage::split("UFO spotted.");
	check(lines.size() == 1 && lines[0] == "UFO spotted.", "a short text is one line");

	const UString longText = "Agent Name: Unable to reach destination due to damaged people tube "
	                         "network and / or poor diplomatic relations with Transtellar.";
	lines = EventMessage::split(longText);
	check(lines.size() == 3, format("a long text is three lines, got {0}", lines.size()));
	UString joined;
	for (const auto &line : lines)
	{
		check(line.length() < EventMessage::LINE_LENGTH,
		      format("line \"{0}\" is shorter than 55", line));
		joined += line;
	}
	check(joined == longText, "the lines hold the whole text");
	check(lines[0].back() == ' ', "a line ends after a space");
}

// The log keeps 120 lines, each with its city
void checkLog()
{
	auto state = prepare();
	state->messages.clear();
	for (int i = 0; i < 130; i++)
	{
		state->logMessage(format("Message {0}", i), EventMessage::NO_LOCATION);
	}
	check(state->messages.size() == 120,
	      format("the log keeps 120 lines, has {0}", state->messages.size()));
	check(state->messages.front().text == "Message 10", "the oldest lines go first");
	check(state->messages.back().city == "CITYMAP_HUMAN", "a line keeps its city");
	check(state->messages.back().id != state->messages.front().id, "lines have their own ids");
}

// The texts of the original
void checkTexts()
{
	auto state = prepare();
	StateRef<Vehicle> vehicle;
	for (auto &[id, v] : state->vehicles)
	{
		if (v->owner == state->getPlayer())
		{
			vehicle = {state.get(), id};
			break;
		}
	}
	if (!vehicle)
	{
		check(false, "X-COM has a craft");
		return;
	}
	const UString name = vehicle->name;

	GameVehicleEvent noAmmo(GameEventType::VehicleNoAmmo, vehicle);
	noAmmo.item = "Weapon";
	check(noAmmo.message() == name + ": Weapon out of ammo: Weapon", noAmmo.message());
	GameVehicleEvent rearmed(GameEventType::VehicleRearmed, vehicle);
	check(rearmed.message() == name + ": Vehicle rearmed", rearmed.message());
	GameVehicleEvent refuelled(GameEventType::VehicleRefuelled, vehicle);
	check(refuelled.message() == name + ": Vehicle refuelled", refuelled.message());
	GameVehicleEvent repaired(GameEventType::VehicleRepaired, vehicle);
	check(repaired.message() == "Vehicle Repaired: " + name, repaired.message());

	GameSomethingDiedEvent destroyed(GameEventType::VehicleDestroyed, "Craft", "UFO", {0, 0, 0});
	check(destroyed.message() == "Craft destroyed by UFO", destroyed.message());
	GameSomethingDiedEvent died(GameEventType::AgentDiedCity, "Agent", {0, 0, 0});
	check(died.message() == "Unit killed: Agent", died.message());
	GameSomethingDiedEvent baseLost(GameEventType::BaseDestroyed, "Base", "Aliens", {0, 0, 0});
	check(baseLost.message() == "X-COM base destroyed by hostile forces.", baseLost.message());

	StateRef<Base> base = {state.get(), state->player_bases.begin()->first};
	GameBaseEvent cargo(GameEventType::CargoArrived, base, state->getGovernment());
	check(cargo.message() ==
	          format("Cargo arrived: {0}  Supplier: {1}", base->name, state->getGovernment()->name),
	      cargo.message());
}

// Which messages pause by default: the original's 15 types, not OpenApoc's additions
void checkPauses()
{
	auto pauses = [](GameEventType type)
	{
		auto it = GameEvent::optionsMap.find(type);
		return it != GameEvent::optionsMap.end() && config().getBool(it->second);
	};
	check(pauses(GameEventType::UfoSpotted), "UFO spotted pauses");
	check(pauses(GameEventType::VehicleLightDamage), "light damage pauses");
	check(pauses(GameEventType::VehicleNoFuel), "out of fuel pauses as a vehicle destroyed");
	check(pauses(GameEventType::CargoArrived), "cargo pauses");
	check(pauses(GameEventType::TransferArrived), "a transfer pauses as cargo");
	check(!pauses(GameEventType::AgentDiedCity), "an agent dying does not pause");
	check(!pauses(GameEventType::AgentArrived), "an agent arriving does not pause");
	check(!pauses(GameEventType::BaseDestroyed), "a lost base does not pause");
	check(!pauses(GameEventType::AgentRearmed), "agents rearmed does not pause");
}

// One message per hit, for the most severe band crossed
void checkDamageBands()
{
	const int max = 100;
	auto band = [](int before, int after) { return Vehicle::damageBand(100, before, after); };
	check(band(max, 98) == GameEventType::VehicleLightDamage, "below max - 1 is light");
	check(!band(98, 60).has_value(), "no message within the light band");
	check(band(60, 49) == GameEventType::VehicleModerateDamage, "below half is moderate");
	check(band(max, 10) == GameEventType::VehicleHeavyDamage, "a big hit reports heavy only");
	check(!band(20, 10).has_value(), "no message within the heavy band");
	check(!band(max, 99).has_value(), "99 of 100 is not below max - 1");
	check(!band(max, max).has_value(), "no damage, no message");
}

// A craft with one step of fuel does not launch
void checkLaunch()
{
	auto state = prepare();
	sp<Vehicle> craft;
	for (auto &[id, v] : state->vehicles)
	{
		if (v->owner == state->getPlayer() && v->currentBuilding && v->getEngine() &&
		    v->getEngine()->type->max_ammo > 0)
		{
			craft = v;
			break;
		}
	}
	if (!craft)
	{
		check(false, "X-COM has a docked craft with a fuelled engine");
		return;
	}
	StateRef<Building> target;
	for (auto &b : state->current_city->buildings)
	{
		if (b != craft->currentBuilding)
		{
			target = {state.get(), b};
			break;
		}
	}
	craft->getEngine()->ammo = 1;
	check(!craft->setMission(*state, VehicleMission::gotoBuilding(*state, *craft, target)),
	      "a craft with one step of fuel does not launch");
	craft->getEngine()->ammo = 2;
	check(craft->setMission(*state, VehicleMission::gotoBuilding(*state, *craft, target)),
	      "a craft with more fuel launches");
}

// Agents at a base top up their clips from its stores
void checkAgentRearm()
{
	auto state = prepare();
	for (auto &[id, agent] : state->agents)
	{
		if (agent->owner != state->getPlayer() || !agent->currentBuilding ||
		    !agent->currentBuilding->base)
		{
			continue;
		}
		for (auto &item : agent->equipment)
		{
			if (item->type->type != AEquipmentType::Type::Weapon || !item->payloadType)
			{
				continue;
			}
			auto base = agent->currentBuilding->base;
			const auto ammoType = item->payloadType;
			const int maxAmmo = ammoType->max_ammo;
			item->ammo = 1;
			base->inventoryAgentEquipment[ammoType.id] = maxAmmo;
			state->updateAgentRearm();
			check(item->ammo == maxAmmo, format("the clip is full again ({0})", item->ammo));
			check(base->inventoryAgentEquipment[ammoType.id] == 1,
			      "the stores hold the rounds left over");
			base->inventoryAgentEquipment[ammoType.id] = 0;
			item->ammo = 1;
			state->updateAgentRearm();
			check(item->ammo == 1, "with empty stores the clip keeps its rounds");
			return;
		}
	}
	check(false, "an X-COM agent at a base has a loaded weapon");
}

} // namespace

int main(int argc, char **argv)
{
	config().addPositionalArgument("common", "Common gamestate to load");
	config().addPositionalArgument("gamestate", "Gamestate to load");
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
	commonName = config().getString("common");
	gamestateName = config().getString("gamestate");
	if (commonName.empty() || gamestateName.empty())
	{
		std::cerr << "Must provide common gamestate and gamestate\n";
		config().showHelp();
		return EXIT_FAILURE;
	}

	Framework fw("OpenApoc", false);

	checkSplit();
	checkLog();
	checkTexts();
	checkPauses();
	checkDamageBands();
	checkLaunch();
	checkAgentRearm();

	if (failed)
	{
		return EXIT_FAILURE;
	}
	LogInfo("test_messages passed");
	return EXIT_SUCCESS;
}
