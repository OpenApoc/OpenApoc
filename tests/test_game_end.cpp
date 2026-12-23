// The end of the campaign as in the original (doc/game-end-spec.md)
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/gamestate.h"
#include "game/state/shared/organisation.h"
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

// Winning an alien building's battle scores by its function (score category 7)
void checkAlienBuildingScores()
{
	auto state = prepare();
	const std::map<UString, int> expected = {
	    {"BUILDINGFUNCTION_SLEEPING_CHAMBER", 300},
	    {"BUILDINGFUNCTION_FOOD_CHAMBER", 300},
	    {"BUILDINGFUNCTION_ALIEN_FARM", 250},
	    {"BUILDINGFUNCTION_MAINTENANCE_FACTORY", 300},
	    {"BUILDINGFUNCTION_INCUBATOR_CHAMBER", 400},
	    {"BUILDINGFUNCTION_CONTROL_CHAMBER", 350},
	    {"BUILDINGFUNCTION_SPAWNING_CHAMBER", 400},
	    {"BUILDINGFUNCTION_ORGANIC_FACTORY", 250},
	    {"BUILDINGFUNCTION_MEGAPOD_CHAMBER", 500},
	    {"BUILDINGFUNCTION_DIMENSION_GATE_GENERATOR", 500},
	};
	int found = 0;
	for (const auto &building : state->cities["CITYMAP_ALIEN"]->buildings)
	{
		const auto it = expected.find(building->function.id);
		check(it != expected.end(),
		      format("{0}: unknown function {1}", building.id, building->function.id));
		if (it != expected.end())
		{
			found++;
			check(building->destroyedScore == it->second,
			      format("{0}: score {1}, expected {2}", building.id, building->destroyedScore,
			             it->second));
		}
	}
	check(found == 10, format("{0} alien buildings, expected 10", found));

	GameScore score;
	score.cityDamage = -100;
	score.alienBuildingsDestroyed = 500;
	check(score.getTotal() == 400, format("score total {0}, expected 400", score.getTotal()));
	score.reset();
	check(score.alienBuildingsDestroyed == 0, "score reset keeps alien buildings destroyed");
}

// The weekly check after the overheads ends the game below -5,000
void checkBadDebts()
{
	auto state = prepare();
	state->fundingTerminated = true;
	state->getPlayer()->balance = 0;
	state->weeklyPlayerUpdate();
	const int overheads = -state->getPlayer()->balance;
	check(overheads > 0, format("weekly overheads {0}", overheads));

	for (const auto &[after, lost] : std::vector<std::pair<int, bool>>{
	         {-5001, true}, {-5000, false}, {-4999, false}, {-100000, true}, {0, false}})
	{
		state->getPlayer()->balance = after + overheads;
		state->weeklyPlayerUpdate();
		check(state->getPlayer()->balance == after,
		      format("balance after overheads {0}, expected {1}", state->getPlayer()->balance,
		             after));
		check(state->hasBadDebts() == lost, format("balance {0}: bad debts {1}, expected {2}",
		                                           after, state->hasBadDebts(), lost));
	}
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

	checkAlienBuildingScores();
	checkBadDebts();

	if (failed)
	{
		return EXIT_FAILURE;
	}
	LogInfo("test_game_end passed");
	return EXIT_SUCCESS;
}
