// The aliens' all-out attack after the Control Chamber, as in the original
// (doc/all-out-attack-spec.md)
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/vehicletype.h"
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
	state->current_city = {state.get(), "CITYMAP_HUMAN"};
	return state;
}

// The original's UFO types 1 to 9, in its order
const std::vector<UString> TYPES = {"VEHICLETYPE_ALIEN_SCOUT",
                                    "VEHICLETYPE_ALIEN_TRANSPORTER",
                                    "VEHICLETYPE_ALIEN_FAST_ATTACK_SHIP",
                                    "VEHICLETYPE_ALIEN_DESTROYER",
                                    "VEHICLETYPE_ALIEN_ASSAULT_SHIP",
                                    "VEHICLETYPE_ALIEN_BOMBER",
                                    "VEHICLETYPE_ALIEN_ESCORT",
                                    "VEHICLETYPE_ALIEN_BATTLESHIP",
                                    "VEHICLETYPE_ALIEN_MOTHERSHIP"};

// UFOs of each original type (1 to 9) in the given city
std::map<int, int> ufos(GameState &state, const UString &city)
{
	std::map<int, int> count;
	for (auto &v : state.vehicles)
	{
		if (v.second->owner == state.getAliens() && v.second->city.id == city)
		{
			auto it = std::find(TYPES.begin(), TYPES.end(), v.second->type.id);
			if (it != TYPES.end())
			{
				count[(int)(it - TYPES.begin()) + 1]++;
			}
		}
	}
	return count;
}

// Gives the alien dimension the given number of UFOs of each type 1 to 9
void stockUp(GameState &state, int each)
{
	StateRef<City> alienCity{&state, "CITYMAP_ALIEN"};
	auto stock = ufos(state, "CITYMAP_ALIEN");
	for (int t = 0; t < (int)TYPES.size(); t++)
	{
		for (int i = stock[t + 1]; i < each; i++)
		{
			alienCity->placeVehicle(state, {&state, TYPES[t]}, state.getAliens());
		}
	}
}

// With a full stock: 20 UFOs dealt round robin from type 1, launched on top of the stock
void checkAttack()
{
	auto state = prepare();
	stockUp(*state, 3);
	const auto stockBefore = ufos(*state, "CITYMAP_ALIEN");
	auto humanBefore = ufos(*state, "CITYMAP_HUMAN");
	state->alienAllOutAttack = true;
	state->invasion();

	check(!state->alienAllOutAttack, "the flag is cleared once the attack is launched");
	check(ufos(*state, "CITYMAP_ALIEN") == stockBefore,
	      "the alien dimension's stock is not lowered");
	auto human = ufos(*state, "CITYMAP_HUMAN");
	int total = 0;
	for (int type = 1; type <= 9; type++)
	{
		const int launched = human[type] - humanBefore[type];
		total += launched;
		const int expected = type <= 2 ? 3 : 2;
		check(launched == expected,
		      format("type {0}: {1} UFOs launched, {2} expected", type, launched, expected));
	}
	check(total == 20, format("20 UFOs launched ({0})", total));

	int attackers = 0;
	for (auto &v : state->vehicles)
	{
		auto &ufo = *v.second;
		if (ufo.owner != state->getAliens() || ufo.city.id != "CITYMAP_HUMAN")
		{
			continue;
		}
		// The first one comes through the gate at once, so look past the arrival
		auto attack =
		    std::find_if(ufo.missions.begin(), ufo.missions.end(), [](const VehicleMission &m)
		                 { return m.type == VehicleMission::MissionType::AttackBuilding; });
		if (attack == ufo.missions.end())
		{
			continue;
		}
		check((bool)attack->targetBuilding, format("{0} has a target building", ufo.name));
		if (attack->targetBuilding)
		{
			auto owner = attack->targetBuilding->owner;
			check(state->getAliens()->getRelationTo(owner) < 75.0f && !owner->takenOver,
			      "the target's owner is neither allied with nor held by the aliens");
		}
		attackers++;
	}
	check(attackers == 20, format("20 attackers on their way ({0})", attackers));
}

// With fewer than 10 UFOs to deal the attack is called off and a normal wave comes
void checkCalledOff()
{
	auto state = prepare();
	state->alienAllOutAttack = true;
	const auto stock = ufos(*state, "CITYMAP_ALIEN");
	int available = 0;
	for (auto &s : stock)
	{
		available += s.second;
	}
	if (available >= 10)
	{
		LogWarning("Skipping the called-off check: the new game has {0} UFOs", available);
		return;
	}
	const auto human = ufos(*state, "CITYMAP_HUMAN");
	state->invasion();
	check(!state->alienAllOutAttack, "the flag is cleared when the attack is called off");
	auto after = ufos(*state, "CITYMAP_HUMAN");
	int launched = 0;
	for (auto &a : after)
	{
		launched += a.second - (human.count(a.first) ? human.at(a.first) : 0);
	}
	check(launched < 10, format("no all-out attack ({0} UFOs of types 1 to 9 came)", launched));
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

	checkAttack();
	checkCalledOff();

	if (failed)
	{
		return EXIT_FAILURE;
	}
	LogInfo("test_all_out_attack passed");
	return EXIT_SUCCESS;
}
