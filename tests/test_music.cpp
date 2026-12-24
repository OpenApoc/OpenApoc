// The original's music groups and track choice (doc/music-spec.md)
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/jukebox.h"
#include "framework/logger.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/shared/organisation.h"
#include <iostream>
#include <set>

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
	return state;
}

void addUFO(GameState &state, int number)
{
	auto ufo = mksp<Vehicle>();
	ufo->owner = state.getAliens();
	ufo->city = {&state, "CITYMAP_HUMAN"};
	ufo->health = 100;
	state.vehicles[format("VEHICLE_MUSIC_TEST_{0}", number)] = ufo;
}

// The city group by alien UFOs in the human city, and the alien dimension (spec 1)
void checkCityGroups()
{
	auto state = prepare();
	for (auto it = state->vehicles.begin(); it != state->vehicles.end();)
	{
		if (it->second->owner == state->getAliens())
			it = state->vehicles.erase(it);
		else
			++it;
	}
	check(state->getCityMusic() == JukeBox::PlayList::City, "no UFO plays the calm group");
	addUFO(*state, 0);
	check(state->getCityMusic() == JukeBox::PlayList::Tactical, "one UFO plays the tense group");
	for (int i = 1; i < 5; i++)
	{
		addUFO(*state, i);
	}
	check(state->getCityMusic() == JukeBox::PlayList::Tactical, "five UFOs play the tense group");
	addUFO(*state, 5);
	check(state->getCityMusic() == JukeBox::PlayList::Action, "six UFOs play the action group");

	// A destroyed UFO does not count, nor one in the alien dimension
	state->vehicles["VEHICLE_MUSIC_TEST_5"]->health = 0;
	state->vehicles["VEHICLE_MUSIC_TEST_4"]->city = {state.get(), "CITYMAP_ALIEN"};
	check(state->getCityMusic() == JukeBox::PlayList::Tactical, "dead or away UFOs do not count");

	// The alien dimension plays the alien group, and from then on the calm group is alien too
	for (int i = 0; i < 6; i++)
	{
		state->vehicles.erase(format("VEHICLE_MUSIC_TEST_{0}", i));
	}
	state->current_city = {state.get(), "CITYMAP_ALIEN"};
	check(state->getCityMusic() == JukeBox::PlayList::Alien, "the alien dimension plays group 4");
	state->current_city = {state.get(), "CITYMAP_HUMAN"};
	check(state->getCityMusic() == JukeBox::PlayList::Alien, "after a visit, calm plays alien");
	addUFO(*state, 0);
	check(state->getCityMusic() == JukeBox::PlayList::Tactical, "after a visit, tense stays tense");
}

// The track choice within each group (spec 2)
void checkPicks()
{
	Xorshift128Plus<uint64_t> rng;
	MusicPicker picker;
	const std::set<int> calm = {0, 9}, calmExtras = {2, 3, 4, 7};
	int extras = 0, picks = 10000, last = -1;
	bool lastExtra = false;
	for (int i = 0; i < picks; i++)
	{
		auto track = picker.next(JukeBox::PlayList::City, rng);
		bool extra = calmExtras.count(track) != 0;
		check(extra || calm.count(track) != 0, "the calm group plays only its six tracks");
		check(!(extra && lastExtra), "no two calm extras in a row");
		if (!extra && !lastExtra && last != -1)
		{
			check(track != last, "two calm picks in a row differ");
		}
		extras += extra ? 1 : 0;
		lastExtra = extra;
		last = extra ? last : track;
	}
	// One pick in five after a normal one: a sixth of all picks
	check(extras > picks / 6 - 300 && extras < picks / 6 + 300, "a sixth of calm picks are extras");

	std::map<int, int> tense;
	for (int i = 0; i < picks; i++)
	{
		tense[picker.next(JukeBox::PlayList::Tactical, rng)]++;
	}
	check(tense.count(9) == 0, "UNSETTLE is never played");
	check(tense.size() == 9, "the tense group plays its nine other tracks");

	std::set<int> action, alien;
	for (int i = 0; i < picks; i++)
	{
		action.insert(picker.next(JukeBox::PlayList::Action, rng));
		alien.insert(picker.next(JukeBox::PlayList::Alien, rng));
	}
	check(action.size() == 8 && *action.rbegin() == 7, "the action group plays all 8 tracks");
	check(alien.size() == 5 && *alien.rbegin() == 4, "the alien group plays all 5 tracks");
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

	checkCityGroups();
	checkPicks();

	if (failed)
	{
		return EXIT_FAILURE;
	}
	LogInfo("test_music passed");
	return EXIT_SUCCESS;
}
