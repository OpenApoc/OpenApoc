#include "framework/configfile.h"
#include "framework/filesystem.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/agentmission.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/baselayout.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "game/state/tilemap/tilemap.h"
#include <iostream>
#include <sstream>
#include <thread>

using namespace OpenApoc;

// Building::currentAgents and Agent::currentBuilding describe the same thing from both ends. If a
// building keeps listing an agent that has moved on, that entry outlives the agent: once the agent
// dies and is erased from the state, the next pass over currentAgents crashes the game (#1712).

static int countListings(const GameState &state, const UString &agentId)
{
	int count = 0;
	for (const auto &b : state.buildings)
	{
		for (const auto &a : b.second->currentAgents)
		{
			if (a.id == agentId)
			{
				count++;
			}
		}
	}
	return count;
}

static StateRef<Agent> findSoldierAtHome(GameState &state)
{
	for (auto &a : state.agents)
	{
		if (a.second->owner == state.getPlayer() &&
		    a.second->type->role == AgentType::Role::Soldier && a.second->currentBuilding &&
		    a.second->currentBuilding == a.second->homeBuilding && !a.second->isDead())
		{
			return {&state, a.first};
		}
	}
	return {};
}

// The starting base is random, and not every pair of buildings is connected for pedestrians
static StateRef<Building> findBuildingInWalkingDistance(const StateRef<Building> &origin)
{
	auto &map = *origin->city->map;
	for (auto &b : origin->city->buildings)
	{
		if (b == origin)
		{
			continue;
		}
		const auto path =
		    map.findShortestPath(origin->crewQuarters, b->crewQuarters, 2000, AgentTileHelper{map});
		if (!path.empty() && path.back() == b->crewQuarters)
		{
			return b;
		}
	}
	return {};
}

static bool isOnlyIn(const GameState &state, const StateRef<Agent> &agent,
                     const StateRef<Building> &building)
{
	if (agent->currentBuilding != building)
	{
		LogError("Agent {0} should be in {1}, is in \"{2}\"", agent.id, building.id,
		         agent->currentBuilding.id);
		return false;
	}
	const int listings = countListings(state, agent.id);
	if (listings != 1 || building->currentAgents.count(agent) != 1)
	{
		LogError("Agent {0} should be listed by {1} alone, is listed by {2} building(s)", agent.id,
		         building.id, listings);
		return false;
	}
	return true;
}

// A teleporting agent goes straight from one building into another
static bool test_teleport_leaves_previous_building(GameState &state, StateRef<Agent> agent,
                                                   StateRef<Building> destination)
{
	agent->teleportTicksAccumulated = TELEPORT_TICKS_REQUIRED_AGENT;
	agent->setMission(state, AgentMission::gotoBuilding(state, *agent, destination, true));
	return isOnlyIn(state, agent, destination);
}

// An agent transferred while aboard a craft plans a route on the spot. Let out of the craft into
// the building it is parked in, they then walk that route to the new home.
static bool test_transfer_aboard_vehicle_leaves_previous_building(GameState &state,
                                                                  StateRef<Agent> agent,
                                                                  StateRef<Building> destination)
{
	auto origin = agent->currentBuilding;
	StateRef<VehicleType> type{&state, "VEHICLETYPE_VALKYRIE_INTERCEPTOR"};
	auto vehicle = origin->city->placeVehicle(state, type, state.getPlayer(), origin);
	agent->enterVehicle(state, {&state, vehicle});
	if (!agent->currentVehicle || countListings(state, agent.id) != 0)
	{
		LogError("Agent {0} should have boarded the vehicle and left {1}", agent.id, origin.id);
		return false;
	}

	agent->transfer(state, destination);
	agent->enterBuilding(state, origin);

	for (int i = 0; i < 200000 && agent->currentBuilding != destination; i++)
	{
		agent->update(state, 4);
	}
	return isOnlyIn(state, agent, destination);
}

static bool test_dead_agent_is_not_listed(GameState &state, StateRef<Agent> agent)
{
	agent->die(state, true);
	if (countListings(state, agent.id) != 0)
	{
		LogError("Dead agent {0} is still listed by a building", agent.id);
		return false;
	}
	return true;
}

// Saves made before the fix already carry the stale entries, some of them for agents that no
// longer exist. Loading has to drop those and keep the correct ones.
static bool test_stale_entries_dropped_on_load(sp<GameState> state, StateRef<Agent> agent,
                                               StateRef<Building> other)
{
	const UString home = agent->currentBuilding.id;
	other->currentAgents.insert(agent);
	StateRef<Agent> missing;
	missing.id = "AGENT_THAT_DIED";
	other->currentAgents.insert(missing);

	std::stringstream ss;
	ss << "openapoc_test_agent_building_membership-" << std::this_thread::get_id();
	const auto tempPath = fs::temp_directory_path() / ss.str();
	const UString pathString(tempPath.string());
	const bool saved = state->saveGame(pathString);
	auto loaded = mksp<GameState>();
	const bool ok = saved && loaded->loadGame(pathString);
	fs::remove(tempPath);
	if (!ok)
	{
		LogError("Failed to save and reload the gamestate");
		return false;
	}
	loaded->initState();

	if (countListings(*loaded, missing.id) != 0)
	{
		LogError("Loading kept a building entry for an agent that does not exist");
		return false;
	}
	return isOnlyIn(*loaded, {loaded.get(), agent.id}, {loaded.get(), home});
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
	state->fillPlayerStartingProperty();

	auto agent = findSoldierAtHome(*state);
	if (!agent)
	{
		LogError("No soldier in their home building");
		return EXIT_FAILURE;
	}
	const auto home = agent->currentBuilding;
	const auto other = findBuildingInWalkingDistance(home);
	if (!other)
	{
		LogError("No building can be reached on foot from {0}", home.id);
		return EXIT_FAILURE;
	}

	// Run all of them, so one failure does not hide the others
	bool success = true;
	const auto check = [&success](const char *name, bool passed)
	{
		std::cerr << (passed ? "PASS " : "FAIL ") << name << "\n";
		success = success && passed;
	};
	check("transfer aboard vehicle",
	      test_transfer_aboard_vehicle_leaves_previous_building(*state, agent, other));
	// Start the next one from a clean slate whatever the result above was
	for (auto &b : state->buildings)
	{
		b.second->currentAgents.erase(agent);
	}
	agent->enterBuilding(*state, home);
	check("teleport", test_teleport_leaves_previous_building(*state, agent, other));
	check("death", test_dead_agent_is_not_listed(*state, agent));

	auto survivor = findSoldierAtHome(*state);
	check("stale entries on load",
	      survivor && test_stale_entries_dropped_on_load(state, survivor, other));

	return success ? EXIT_SUCCESS : EXIT_FAILURE;
}
