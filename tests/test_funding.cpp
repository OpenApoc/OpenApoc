// Weekly funding as in the original (doc/weekly-funding-spec.md)
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/base.h"
#include "game/state/city/facility.h"
#include "game/state/gamestate.h"
#include "game/state/shared/organisation.h"
#include <algorithm>
#include <cmath>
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

// A new game pays no grant: X-COM starts with the difficulty's funds
void checkNewGame()
{
	auto state = mksp<GameState>();
	if (!state->loadGame(commonName) || !state->loadGame(gamestateName))
	{
		LogError("Failed to load the game state");
		exit(EXIT_FAILURE);
	}
	const int balance = state->getPlayer()->balance;
	const int income = state->getPlayer()->income;
	state->startGame();
	check(state->getPlayer()->balance == balance,
	      format("new game balance {0}, expected {1}", state->getPlayer()->balance, balance));
	check(state->getPlayer()->income == income,
	      format("new game grant {0}, expected {1}", state->getPlayer()->income, income));
}

struct Week
{
	int balance;   // X-COM's balance after the weekly step
	int grant;     // next week's grant
	int govChange; // change of the government's balance
	bool stopped;
};

// Runs one weekly funding step with no overheads
Week runWeek(GameState &state, int grant, int govBalance, int weekScore, int totalScore,
             float govRelation)
{
	auto player = state.getPlayer();
	auto gov = state.getGovernment();
	state.agents.clear();
	for (auto &[id, base] : state.player_bases)
	{
		base->facilities.clear();
	}
	state.fundingTerminated = false;
	player->balance = 0;
	player->income = grant;
	gov->balance = govBalance;
	gov->current_relations[player] = govRelation;
	state.weekScore.reset();
	state.totalScore.reset();
	state.weekScore.tacticalMissions = weekScore;
	state.totalScore.tacticalMissions = totalScore + weekScore;
	state.weeklyPlayerUpdate();
	return {player->balance, player->income, gov->balance - govBalance, state.fundingTerminated};
}

// The grant is paid in full, then next week's is assessed, limited and paid by the government
void checkWeeklyFunding()
{
	auto state = prepare();
	const int F = 90000;
	const int rich = 10000000;

	auto w = runWeek(*state, F, rich, 0, 0, 0);
	check(w.balance == F && w.grant == F && w.govChange == -F && !w.stopped,
	      format("neutral week: balance {0}, grant {1}, government {2}", w.balance, w.grant,
	             w.govChange));

	w = runWeek(*state, F, rich, 1000, 0, 0);
	check(w.balance == F && w.grant == F + F / 16 && w.govChange == -(F + F / 16),
	      format("score 1000: grant {0}, expected {1}", w.grant, F + F / 16));

	w = runWeek(*state, F, rich, -500, 0, 0);
	check(w.grant == F - F / 10,
	      format("score -500: grant {0}, expected {1}", w.grant, F - F / 10));

	// The government's funds cap next week's grant, not this week's
	w = runWeek(*state, F, F, 1000, 0, 0);
	check(w.balance == F && w.grant == F / 2 && w.govChange == -F / 2 && state->fundingCut,
	      format("poor government: balance {0}, grant {1}, government {2}", w.balance, w.grant,
	             w.govChange));
	w = runWeek(*state, F, -100, 1000, 0, 0);
	check(w.balance == F && w.grant == 0 && w.govChange == 0 && state->fundingAdjustment == 0,
	      format("bankrupt government: balance {0}, grant {1}", w.balance, w.grant));

	// A hostile government or a total score below -2400 before this week stops funding and takes
	// this week's grant back
	w = runWeek(*state, F, rich, 0, 0, -51);
	check(w.balance == 0 && w.grant == 0 && w.govChange == 0 && w.stopped,
	      format("hostile government: balance {0}, grant {1}, stopped {2}", w.balance, w.grant,
	             w.stopped));
	w = runWeek(*state, F, rich, 0, -2401, 0);
	check(w.balance == 0 && w.grant == 0 && w.stopped, "total score -2401 stops funding");
	w = runWeek(*state, F, rich, -3000, -2400, 0);
	check(w.balance == F && w.stopped == false,
	      "total score -2400 before this week does not stop funding, whatever this week's");

	// Once stopped, nothing is paid
	runWeek(*state, F, rich, 0, 0, -51);
	state->getPlayer()->balance = 0;
	state->weeklyPlayerUpdate();
	check(state->getPlayer()->balance == 0, "no grant after funding stopped");
}

// Only finished facilities cost upkeep
void checkUpkeep()
{
	auto state = prepare();
	state->fundingTerminated = true;
	state->getPlayer()->income = 0;
	state->agents.clear();
	auto &facilities = state->player_bases.begin()->second->facilities;
	int finished = 0;
	for (auto &f : facilities)
	{
		f->buildTime = 0;
		finished += f->type->weeklyCost;
	}
	state->getPlayer()->balance = 0;
	state->weeklyPlayerUpdate();
	check(state->getPlayer()->balance == -finished,
	      format("upkeep {0}, expected {1}", -state->getPlayer()->balance, finished));

	int building = 0;
	for (auto &f : facilities)
	{
		if (f->type->weeklyCost > 0)
		{
			f->buildTime = 3;
			building += f->type->weeklyCost;
			break;
		}
	}
	check(building > 0, "a facility with upkeep to build");
	state->getPlayer()->balance = 0;
	state->weeklyPlayerUpdate();
	check(state->getPlayer()->balance == -(finished - building),
	      format("upkeep with one facility building {0}, expected {1}",
	             -state->getPlayer()->balance, finished - building));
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

	checkNewGame();
	checkWeeklyFunding();
	checkUpkeep();

	if (failed)
	{
		return EXIT_FAILURE;
	}
	LogInfo("test_funding passed");
	return EXIT_SUCCESS;
}
