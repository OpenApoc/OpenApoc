#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/scenery.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/scenerytiletype.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/organisation.h"
#include "game/state/tilemap/tilemap.h"
#include <iostream>

using namespace OpenApoc;

// Some buildings have landing pads with another part of the building right above them. Craft cannot
// reach those, and one that picks such a pad because it is the closest hovers over the roof
// forever.

static bool isBuiltOver(TileMap &map, const Vec3<int> &pad)
{
	const auto above = map.getTile(pad.x, pad.y, pad.z + 1);
	return above->presentScenery && !above->presentScenery->type->isLandingPad;
}

static Vec3<int> firstClearTileAbove(TileMap &map, Vec3<int> position)
{
	do
	{
		position.z++;
	} while (position.z < map.size.z - 1 && map.getTile(position)->presentScenery);
	return position;
}

static bool test_lands_when_closest_pad_is_covered(GameState &state, StateRef<Building> building,
                                                   const Vec3<int> &coveredPad)
{
	auto &map = *building->city->map;
	StateRef<VehicleType> type{&state, "VEHICLETYPE_AIRTAXI"};
	const auto start = firstClearTileAbove(map, coveredPad);
	auto taxi = building->city->placeVehicle(state, type, state.getPlayer(),
	                                         Vec3<float>(start) + Vec3<float>{0.5f, 0.5f, 0.5f});
	taxi->setMission(state, VehicleMission::gotoBuilding(state, *taxi, building));

	const unsigned ticksPerUpdate = 4;
	for (unsigned ticks = 0; ticks < TICKS_PER_MINUTE && !taxi->currentBuilding;
	     ticks += ticksPerUpdate)
	{
		taxi->update(state, ticksPerUpdate);
	}
	const bool landed = taxi->currentBuilding == building;
	if (!landed)
	{
		LogError("Taxi heading for {0} did not land, it is at {1} above the covered pad {2}",
		         building.id, taxi->position, coveredPad);
	}
	taxi->die(state, true);
	return landed;
}

int main(int argc, char **argv)
{
	config().addPositionalArgument("common", "Common gamestate to load");
	config().addPositionalArgument("gamestate", "Gamestate to load");
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
	const auto common_name = config().getString("common");
	const auto gamestate_name = config().getString("gamestate");
	if (common_name.empty() || gamestate_name.empty())
	{
		std::cerr << "Must provide common gamestate and gamestate\n";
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

	StateRef<City> city{state.get(), "CITYMAP_HUMAN"};
	int tested = 0;
	bool success = true;
	for (auto &b : city->buildings)
	{
		for (auto &pad : b->landingPadLocations)
		{
			if (isBuiltOver(*city->map, pad))
			{
				tested++;
				success = test_lands_when_closest_pad_is_covered(*state, b, pad) && success;
			}
		}
	}
	if (tested == 0)
	{
		LogError("This city has no covered landing pads, nothing was tested");
		return EXIT_FAILURE;
	}
	LogInfo("Tested {0} covered landing pads", tested);
	return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
