// Checks OpenApoc's alien life cycle against doc/first-infestation-spec.md (behaviour of the
// original game, CD v1.0).

#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gamestate.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/city/vehicletype.h"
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

// Before any damage every building is fully intact.
static bool test_initial_part_count(sp<GameState> state)
{
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	for (auto &b : city->buildings)
	{
		if (b->initialPartCount != b->countActiveTiles())
		{
			LogError("Building {0}: {1} original parts but {2} standing in a new game", b.id,
			         b->initialPartCount, b->countActiveTiles());
			return false;
		}
		if (!b->isAtLeastTenPercentIntact())
		{
			LogError("Building {0} not intact in a new game", b.id);
			return false;
		}
	}
	return true;
}

// Spec section 4: any intact building whose centre is at 2 * max + min < 61 from the UFO.
static bool test_infiltration_target(sp<GameState> state)
{
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	auto ufo = mksp<Vehicle>();
	ufo->city = city;
	ufo->position = {50.5f, 70.5f, 9.0f};
	auto metric = [&](const StateRef<Building> &b)
	{
		const auto centre = (b->bounds.p0 + b->bounds.p1) / 2;
		const int dx = std::abs(centre.x - 50);
		const int dy = std::abs(centre.y - 70);
		return 2 * std::max(dx, dy) + std::min(dx, dy);
	};
	std::set<UString> candidates;
	for (auto &b : city->buildings)
	{
		if (metric(b) < 61)
		{
			candidates.insert(b.id);
		}
	}
	if (candidates.size() < 2)
	{
		LogError("Test position has too few candidate buildings ({0})", candidates.size());
		return false;
	}
	std::set<UString> picked;
	for (int i = 0; i < 2000; i++)
	{
		auto b = VehicleMission::pickInfiltrationTarget(*state, *ufo);
		if (!b)
		{
			LogError("No target picked although candidates exist");
			return false;
		}
		if (!candidates.count(b.id))
		{
			LogError("Picked {0} at distance {1}, outside the range", b.id, metric(b));
			return false;
		}
		picked.insert(b.id);
	}
	if (picked.size() != candidates.size())
	{
		LogError("Only {0} of {1} candidates were ever picked", picked.size(), candidates.size());
		return false;
	}
	return true;
}

static int countCityAliens(sp<GameState> state)
{
	int total = 0;
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	for (auto &b : city->buildings)
	{
		for (auto &c : b->current_crew)
		{
			total += c.second;
		}
	}
	return total;
}

static void clearCityAliens(sp<GameState> state)
{
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	for (auto &b : city->buildings)
	{
		b->current_crew.clear();
	}
}

static StateRef<Building> buildingWithoutBase(sp<GameState> state)
{
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	for (auto &b : city->buildings)
	{
		if (!b->base && b->isAtLeastTenPercentIntact())
		{
			return b;
		}
	}
	return {};
}

// Spec section 4: a Scout deposits 13 aliens; movement may spread them but not lose any.
static bool test_scout_deposit(sp<GameState> state)
{
	StateRef<VehicleType> scout{state.get(), UString("VEHICLETYPE_ALIEN_SCOUT")};
	auto building = buildingWithoutBase(state);
	for (int i = 0; i < 50; i++)
	{
		clearCityAliens(state);
		VehicleMission::depositAliens(*state, *building, *scout);
		if (countCityAliens(state) != 13)
		{
			LogError("A Scout deposit put {0} aliens into the city, expected 13",
			         countCityAliens(state));
			return false;
		}
	}
	clearCityAliens(state);
	return true;
}

// Spec section 4, "Base defence started by a UFO": the deposit crew without eggs, chrysalises
// and queenspawn.
static bool test_base_attackers(sp<GameState> state)
{
	auto check = [&](const char *ufo, std::map<UString, int> expected)
	{
		StateRef<VehicleType> type{state.get(), UString(ufo)};
		std::map<UString, int> got;
		for (auto &a : VehicleMission::getBaseAttackers(*state, *type))
		{
			got[a.first.id] = a.second;
		}
		if (got != expected)
		{
			LogError("{0} base attackers differ from the spec", ufo);
			for (auto &g : got)
			{
				LogError("  got {0} x{1}", g.first, g.second);
			}
			return false;
		}
		return true;
	};
	return check("VEHICLETYPE_ALIEN_SCOUT", {{"AGENTTYPE_BRAINSUCKER", 2},
	                                         {"AGENTTYPE_MULTIWORM", 2},
	                                         {"AGENTTYPE_ANTHROPOD", 1},
	                                         {"AGENTTYPE_SPITTER", 5}}) &&
	       check("VEHICLETYPE_ALIEN_PROBE", {{"AGENTTYPE_BRAINSUCKER", 1},
	                                         {"AGENTTYPE_ANTHROPOD", 1},
	                                         {"AGENTTYPE_SPITTER", 2}});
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
	    {"initial part count", test_initial_part_count},
	    {"infiltration target", test_infiltration_target},
	    {"scout deposit", test_scout_deposit},
	    {"base attackers", test_base_attackers},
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
