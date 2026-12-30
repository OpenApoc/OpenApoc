#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/vehicletype.h"

using namespace OpenApoc;

// Where a vehicle's sprite is anchored decides whether it appears on the road or beside it.
// Road vehicles stand on the road surface, so their sprite needs the full offset of the original
// game. Flying craft are positioned half a level above the floor of their tile, so theirs is
// smaller by the height of that half level (8 pixels for a craft that is one tile in size).
int main(int argc, char **argv)
{
	config().addPositionalArgument("common", "Common gamestate to load");
	config().addPositionalArgument("gamestate", "Gamestate to load");
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}

	Framework fw("OpenApoc", false);
	auto state = mksp<GameState>();
	if (!state->loadGame(config().getString("common")) ||
	    !state->loadGame(config().getString("gamestate")))
	{
		LogError("Failed to load gamestate");
		return EXIT_FAILURE;
	}

	int failures = 0;
	int groundTypes = 0;
	for (auto &t : state->vehicle_types)
	{
		if (!t.second->isGround())
		{
			continue;
		}
		groundTypes++;
		const auto &offset = t.second->image_offset;
		if (offset.x != 16.0f || offset.y != 16.0f)
		{
			LogWarning("FAIL: {0} has sprite offset {1},{2}, expected 16,16", t.first, offset.x,
			           offset.y);
			failures++;
		}
	}
	if (groundTypes == 0)
	{
		LogWarning("FAIL: no road vehicle types found");
		failures++;
	}

	StateRef<VehicleType> hovercar{state.get(), "VEHICLETYPE_PHOENIX_HOVERCAR"};
	if (hovercar->image_offset.x != 32.0f || hovercar->image_offset.y != 24.0f)
	{
		LogWarning("FAIL: flying craft has sprite offset {0},{1}, expected 32,24",
		           hovercar->image_offset.x, hovercar->image_offset.y);
		failures++;
	}
	return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
