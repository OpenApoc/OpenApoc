// Verifies which nearby vehicles are sent home after a UFO recovery (#1785).
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battledoor.h"
#include "game/state/battle/battlescanner.h"
#include "game/state/battle/battleunit.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/city/vequipment.h"
#include "game/state/gamestate.h"
#include "game/state/rules/aequipmenttype.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/rules/city/vequipmenttype.h"
#include <iostream>

using namespace OpenApoc;

static sp<Vehicle> placeWaitingVehicle(GameState &state, StateRef<City> city, const UString &type,
                                       Vec3<float> position)
{
	auto vehicle = city->placeVehicle(state, {&state, type}, state.getPlayer(), position, 0.0f);
	vehicle->homeBuilding = city->buildings.front();
	// Only the modules added by the test should provide any capacity
	vehicle->equipment.remove_if(
	    [](const sp<VEquipment> &equipment)
	    { return equipment->type->type == EquipmentSlotType::VehicleGeneral; });
	vehicle->setMission(state, VehicleMission::snooze(state, *vehicle, TICKS_PER_SECOND));
	return vehicle;
}

static bool isWaiting(const Vehicle &vehicle)
{
	return vehicle.missions.size() == 1 &&
	       vehicle.missions.front().type == VehicleMission::MissionType::Snooze;
}

static bool isReturning(const Vehicle &vehicle)
{
	for (const auto &mission : vehicle.missions)
	{
		if (mission.type == VehicleMission::MissionType::GotoBuilding &&
		    mission.targetBuilding == vehicle.homeBuilding)
		{
			return true;
		}
	}
	return false;
}

static bool test_only_loaded_vehicles_return(GameState &state)
{
	StateRef<City> city{&state, "CITYMAP_HUMAN"};
	const Vec3<float> crashSite{20, 20, 5};

	auto ufo = city->placeVehicle(state, {&state, "VEHICLETYPE_ALIEN_ASSAULT_SHIP"},
	                              state.getAliens(), crashSite, 0.0f);
	const UString craftType = "VEHICLETYPE_VALKYRIE_INTERCEPTOR";
	auto recoveryCraft = placeWaitingVehicle(state, city, craftType, crashSite);
	auto emptyVehicle =
	    placeWaitingVehicle(state, city, craftType, crashSite + Vec3<float>{1, 0, 0});
	auto cargoVehicle =
	    placeWaitingVehicle(state, city, craftType, crashSite + Vec3<float>{0, 1, 0});
	if (!cargoVehicle->addEquipment(state, {&state, "VEQUIPMENTTYPE_CARGO_MODULE"}))
	{
		LogError("Failed to fit the cargo module");
		return false;
	}
	if (!isWaiting(*recoveryCraft) || !isWaiting(*emptyVehicle) || !isWaiting(*cargoVehicle))
	{
		LogError("Vehicles are not waiting before the battle ends");
		return false;
	}
	if (emptyVehicle->getMaxCargo() != 0 || emptyVehicle->getMaxBio() != 0 ||
	    cargoVehicle->getMaxCargo() == 0)
	{
		LogError("Unexpected vehicle capacities");
		return false;
	}

	auto battle = mksp<Battle>();
	battle->mission_type = Battle::MissionType::UfoRecovery;
	battle->mission_location_vehicle = {&state, ufo};
	battle->player_craft = {&state, recoveryCraft};
	battle->playerWon = true;
	battle->cargoLoot[{&state, "AEQUIPMENTTYPE_MEGAPOL_LAWPISTOL"}] = 1;
	state.current_battle = battle;
	Battle::exitBattle(state);

	if (!emptyVehicle->cargo.empty() || !isWaiting(*emptyVehicle))
	{
		LogError("Vehicle without any capacity did not stay where it was");
		return false;
	}
	if (cargoVehicle->cargo.empty() || !isReturning(*cargoVehicle))
	{
		LogError("Vehicle with a cargo module did not return with the loot");
		return false;
	}
	if (!recoveryCraft->cargo.empty() || !isReturning(*recoveryCraft))
	{
		LogError("Recovery craft did not return empty");
		return false;
	}
	return true;
}

int main(int argc, char **argv)
{
	config().addPositionalArgument("common", "Common gamestate to load");
	config().addPositionalArgument("gamestate", "Gamestate to load");

	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}

	auto gamestate_name = config().getString("gamestate");
	auto common_name = config().getString("common");
	if (common_name.empty() || gamestate_name.empty())
	{
		std::cerr << "Must provide common and gamestate\n";
		config().showHelp();
		return EXIT_FAILURE;
	}

	Framework fw("OpenApoc", false);

	auto state = mksp<GameState>();
	if (!state->loadGame(common_name) || !state->loadGame(gamestate_name))
	{
		LogError("Failed to load gamestate");
		return EXIT_FAILURE;
	}
	state->startGame();
	state->initState();

	if (!test_only_loaded_vehicles_return(*state))
	{
		return EXIT_FAILURE;
	}

	LogInfo("test_nearby_vehicle_loot success");
	return EXIT_SUCCESS;
}
