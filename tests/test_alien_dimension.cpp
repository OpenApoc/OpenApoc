// The periodic steps while the alien dimension is the current city, as in the original
// (doc/alien-dimension-spec.md)
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/city.h"
#include "game/state/gamestate.h"
#include "game/state/shared/doodad.h"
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

constexpr uint64_t WEEK_END = 6 * TICKS_PER_DAY;

// Runs the game across the end of the first week in the given city, with an incursion due;
// returns X-COM's balance change
int crossWeek(GameState &state, const UString &city)
{
	state.current_city = {&state, city};
	state.gameTime = GameTime(WEEK_END - 10);
	state.nextInvasion = WEEK_END;
	state.weekScore.reset();
	state.totalScore.reset();
	const int balance = state.getPlayer()->balance;
	state.update(20);
	return state.getPlayer()->balance - balance;
}

// No weekly step and no incursion in the alien dimension
void checkWeek()
{
	auto state = prepare();
	const int humanChange = crossWeek(*state, "CITYMAP_HUMAN");
	check(humanChange != 0, "the weekly step ran in the human city");
	check(state->nextInvasion > WEEK_END, "the incursion was launched in the human city");

	state = prepare();
	const int alienChange = crossWeek(*state, "CITYMAP_ALIEN");
	check(alienChange == 0,
	      format("no weekly step in the alien dimension (balance change {0})", alienChange));
	check(state->nextInvasion == WEEK_END, "no incursion from the alien dimension");
}

// The alien dimension plays part of a date, then the human city plays the whole date
void checkClock()
{
	auto state = prepare();
	const uint64_t midnight = 3 * TICKS_PER_DAY;
	for (int i = 0; i < 20; i++)
	{
		state->gameTime = GameTime(midnight + 5);
		state->setCityClock(true, false);
		const auto t = state->gameTime.getTicks();
		check(t >= midnight && t < midnight + 12 * TICKS_PER_HOUR,
		      format("the alien dimension starts between 0:00 and 12:00 (ticks {0})", t));
	}

	state->gameTime = GameTime(midnight + TICKS_PER_DAY + 3);
	state->setCityClock(false, true);
	check(state->gameTime.getTicks() == midnight,
	      "back at the start of the date after the alien dimension's midnight");

	state->gameTime = GameTime(midnight + 15 * TICKS_PER_HOUR);
	state->setCityClock(false, false);
	check(state->gameTime.getTicks() == midnight,
	      "back at the start of the date when the alien dimension ends early");
}

std::vector<Vec3<float>> portalPositions(const City &city)
{
	std::vector<Vec3<float>> positions;
	for (auto &p : city.portals)
	{
		positions.push_back(p->position);
	}
	return positions;
}

// The human city's gates move with each incursion, not each week
void checkGates()
{
	auto state = prepare();
	StateRef<City> human{state.get(), "CITYMAP_HUMAN"};
	state->current_city = human;
	state->gameTime = GameTime(TICKS_PER_HOUR);
	state->nextInvasion = TICKS_PER_HOUR + 5;
	const auto before = portalPositions(*human);
	state->update(10);
	check(!human->portals.empty(), "the human city has gates after an incursion");
	check(portalPositions(*human) != before, "the gates moved with the incursion");

	const auto afterIncursion = portalPositions(*human);
	state->nextInvasion = WEEK_END + TICKS_PER_DAY;
	state->gameTime = GameTime(WEEK_END - 10);
	state->update(20);
	check(portalPositions(*human) == afterIncursion, "the weekly step leaves the gates in place");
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

	checkWeek();
	checkClock();
	checkGates();

	if (failed)
	{
		return EXIT_FAILURE;
	}
	LogInfo("test_alien_dimension passed");
	return EXIT_SUCCESS;
}
