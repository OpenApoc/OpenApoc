// Checks OpenApoc's alien life cycle against doc/first-infestation-spec.md (behaviour of the
// original game, CD v1.0).

#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/gamestate.h"
#include "game/state/shared/organisation.h"
#include <iostream>

using namespace OpenApoc;

// Spec section 1: a new game seeds one building whose owner is not hostile to X-COM with
// 1..d/2+2 brainsuckers and 1..d/2+3 anthropods, and nothing else.
static bool test_first_aliens_seed(sp<GameState> state)
{
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	auto clearAll = [&]()
	{
		for (auto &b : city->buildings)
		{
			b->current_crew.clear();
		}
	};
	auto crewOf = [&](StateRef<Building> b, const char *id)
	{
		auto it = b->current_crew.find({state.get(), id});
		return it == b->current_crew.end() ? 0 : it->second;
	};
	const int oldDifficulty = state->difficulty;
	bool ok = true;
	for (int d = 0; d <= 4 && ok; d++)
	{
		state->difficulty = d;
		int maxSuckers = 0, maxAnthropods = 0;
		for (int run = 0; run < 200 && ok; run++)
		{
			clearAll();
			state->seedFirstAliens();
			int infested = 0;
			for (auto &b : city->buildings)
			{
				if (!b->hasAliens())
				{
					continue;
				}
				infested++;
				const int suckers = crewOf(b, "AGENTTYPE_BRAINSUCKER");
				const int anthropods = crewOf(b, "AGENTTYPE_ANTHROPOD");
				int others = 0;
				for (auto &c : b->current_crew)
				{
					others += c.second;
				}
				others -= suckers + anthropods;
				maxSuckers = std::max(maxSuckers, suckers);
				maxAnthropods = std::max(maxAnthropods, anthropods);
				if (suckers < 1 || suckers > d / 2 + 2 || anthropods < 1 ||
				    anthropods > d / 2 + 3 || others != 0 ||
				    b->owner->getRelationTo(state->getPlayer()) < 0.0f)
				{
					LogError("Difficulty {0}: {1} has {2} brainsuckers, {3} anthropods, {4} "
					         "others",
					         d, b.id, suckers, anthropods, others);
					ok = false;
				}
			}
			if (infested != 1)
			{
				LogError("Difficulty {0}: {1} buildings seeded", d, infested);
				ok = false;
			}
		}
		if (ok && (maxSuckers != d / 2 + 2 || maxAnthropods != d / 2 + 3))
		{
			LogError("Difficulty {0}: at most {1} brainsuckers and {2} anthropods in 200 runs", d,
			         maxSuckers, maxAnthropods);
			ok = false;
		}
	}
	state->difficulty = oldDifficulty;
	clearAll();
	return ok;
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

	struct NamedTest
	{
		const char *name;
		bool (*fn)(sp<GameState>);
	};
	const NamedTest tests[] = {
	    {"first aliens seed", test_first_aliens_seed},
	};
	bool ok = true;
	for (auto &t : tests)
	{
		LogInfo("Testing {0}...", t.name);
		if (!t.fn(state))
		{
			LogError("FAILED: {0}", t.name);
			ok = false;
		}
	}
	if (!ok)
	{
		return EXIT_FAILURE;
	}
	LogInfo("test_alien_lifecycle success - all tests passed");
	return EXIT_SUCCESS;
}
