#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battledoor.h"
#include "game/state/battle/battleexplosion.h"
#include "game/state/battle/battlehazard.h"
#include "game/state/battle/battleitem.h"
#include "game/state/battle/battlemappart.h"
#include "game/state/battle/battlescanner.h"
#include "game/state/battle/battleunit.h"
#include "game/state/city/agentmission.h"
#include "game/state/gamestate.h"
#include "game/state/rules/agenttype.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include <iostream>

using namespace OpenApoc;

// How a death in battle changes the morale of everyone else. The expected values are worked out
// by hand from the original game's rule, see Battle::applyDeathMorale.

namespace
{

class MoraleFixture
{
  public:
	GameState &state;
	Battle &battle;
	int nextId = 0;

	MoraleFixture(GameState &state) : state(state), battle(*state.current_battle)
	{
		battle.units.clear();
		state.agent_types["AGENTTYPE_MORALE_TEST"] = mksp<AgentType>();
	}

	sp<BattleUnit> add(StateRef<Organisation> org, Rank rank, int bravery, int squad,
	                   int morale = 100)
	{
		const UString number = std::to_string(nextId++);
		const UString id = "AGENT_MORALE_TEST_" + number;
		auto agent = mksp<Agent>();
		agent->type = {&state, "AGENTTYPE_MORALE_TEST"};
		agent->owner = org;
		agent->rank = rank;
		agent->current_stats.health = 50;
		agent->current_stats.bravery = bravery;
		agent->modified_stats = agent->current_stats;
		agent->modified_stats.morale = morale;
		state.agents[id] = agent;

		auto unit = mksp<BattleUnit>();
		unit->id = "BATTLEUNIT_MORALE_TEST_" + number;
		unit->agent = {&state, id};
		unit->owner = org;
		unit->squadNumber = squad;
		battle.units[unit->id] = unit;
		return unit;
	}

	void kill(const sp<BattleUnit> &unit)
	{
		unit->agent->modified_stats.health = 0;
		battle.applyDeathMorale(*unit);
	}
};

bool expectMorale(const sp<BattleUnit> &unit, int expected, const UString &what)
{
	const int actual = unit->agent->modified_stats.morale;
	if (actual != expected)
	{
		LogError("{0}: expected morale {1}, got {2}", what, expected, actual);
		return false;
	}
	return true;
}

bool testComradesLoseMorale(GameState &state)
{
	MoraleFixture f(state);
	const auto xcom = state.getPlayer();
	auto captain = f.add(xcom, Rank::Captain, 50, 0);
	auto rookie = f.add(xcom, Rank::Rookie, 50, 0);
	auto braveLeader = f.add(xcom, Rank::SquadLeader, 80, 1);
	f.kill(captain);

	// The captain was 8 of 18 points of weight: 44%
	bool ok = expectMorale(rookie, 100 - 52, "rookie who lost the captain");
	ok &= expectMorale(braveLeader, 100 - 30, "brave squad leader");
	return ok;
}

bool testSquadLeadershipSoftensLoss(GameState &state)
{
	MoraleFixture f(state);
	const auto xcom = state.getPlayer();
	auto casualty = f.add(xcom, Rank::Rookie, 50, 0);
	auto led = f.add(xcom, Rank::Rookie, 50, 1);
	f.add(xcom, Rank::Commander, 50, 1);
	auto unled = f.add(xcom, Rank::Rookie, 50, 2);
	f.kill(casualty);

	// 4 of 22 points of weight: 18%
	bool ok = expectMorale(led, 100 - 10, "rookie in the commander's squad");
	ok &= expectMorale(unled, 100 - 21, "rookie in a squad without an officer");
	return ok;
}

bool testUnaffectedUnits(GameState &state)
{
	MoraleFixture f(state);
	const auto xcom = state.getPlayer();
	auto neutral = state.getCivilian();
	neutral->current_relations[xcom] = 0.0f;
	auto casualty = f.add(xcom, Rank::Rookie, 50, 0);
	auto fearless = f.add(xcom, Rank::Rookie, 0, 0);
	auto retreated = f.add(xcom, Rank::Rookie, 50, 0);
	retreated->retreated = true;
	auto bystander = f.add(neutral, Rank::Rookie, 50, 0, 50);
	f.kill(casualty);

	bool ok = expectMorale(fearless, 100, "unit without morale");
	ok &= expectMorale(retreated, 100, "unit that left the battle");
	ok &= expectMorale(bystander, 50, "neutral bystander");
	return ok;
}

bool testMoraleStaysInRange(GameState &state)
{
	MoraleFixture f(state);
	const auto xcom = state.getPlayer();
	auto aliens = state.getAliens();
	aliens->current_relations[xcom] = -100.0f;
	auto casualty = f.add(xcom, Rank::Rookie, 50, 0);
	auto shaken = f.add(xcom, Rank::Rookie, 50, 0, 10);
	auto confident = f.add(aliens, Rank::Rookie, 50, 0, 99);
	f.kill(casualty);

	bool ok = expectMorale(shaken, 0, "shaken unit");
	ok &= expectMorale(confident, 100, "confident enemy");
	return ok;
}

bool testEnemiesGainMorale(GameState &state)
{
	MoraleFixture f(state);
	const auto xcom = state.getPlayer();
	auto aliens = state.getAliens();
	aliens->current_relations[xcom] = -100.0f;
	auto casualty = f.add(xcom, Rank::Rookie, 50, 0);
	f.add(xcom, Rank::Captain, 50, 1);
	f.add(xcom, Rank::Captain, 50, 1);
	auto enemy = f.add(aliens, Rank::Rookie, 50, 0, 50);
	auto otherEnemy = f.add(aliens, Rank::Rookie, 50, 3, 50);
	// Mind controlled: feels with the side it fights for
	auto controlled = f.add(xcom, Rank::Rookie, 50, 4, 50);
	controlled->owner = aliens;
	f.kill(casualty);

	// 4 of 20 points of weight, times 15: 3 points
	bool ok = expectMorale(enemy, 53, "enemy");
	ok &= expectMorale(otherEnemy, 53, "enemy in another squad");
	ok &= expectMorale(controlled, 53, "mind controlled unit");

	// The gain is never more than the casualty's own weight
	MoraleFixture last(state);
	auto lastOne = last.add(xcom, Rank::Rookie, 50, 0);
	auto winner = last.add(aliens, Rank::Rookie, 50, 0, 50);
	last.kill(lastOne);
	ok &= expectMorale(winner, 54, "enemy of the last unit of a side");
	return ok;
}

bool testTeamkillCostsNoExtraMorale(GameState &state)
{
	MoraleFixture f(state);
	const auto xcom = state.getPlayer();
	auto casualty = f.add(xcom, Rank::Rookie, 50, 0);
	auto killer = f.add(xcom, Rank::Rookie, 50, 0);
	casualty->agent->modified_stats.health = 0;
	casualty->scoreDeath(state, {&state, killer->id});

	return expectMorale(killer, 100, "killer of a comrade");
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

	const auto commonName = config().getString("common");
	const auto gamestateName = config().getString("gamestate");
	if (commonName.empty() || gamestateName.empty())
	{
		std::cerr << "Must provide common and gamestate\n";
		config().showHelp();
		return EXIT_FAILURE;
	}

	Framework fw("OpenApoc", false);

	auto state = mksp<GameState>();
	if (!state->loadGame(commonName) || !state->loadGame(gamestateName))
	{
		LogError("Failed to load gamestate");
		return EXIT_FAILURE;
	}
	state->current_battle = mksp<Battle>();

	bool ok = testComradesLoseMorale(*state);
	ok &= testSquadLeadershipSoftensLoss(*state);
	ok &= testUnaffectedUnits(*state);
	ok &= testMoraleStaysInRange(*state);
	ok &= testEnemiesGainMorale(*state);
	ok &= testTeamkillCostsNoExtraMorale(*state);

	// There is no real battle to finish when the state is destroyed
	state->current_battle->units.clear();
	state->current_battle = nullptr;

	return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
