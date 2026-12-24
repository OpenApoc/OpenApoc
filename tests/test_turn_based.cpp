// Plays a real turn-based battle and checks the turn-based rules.
//
// Needs the fully extracted game data, which CI's minimal cd.iso does not provide, so it is
// not add_test()-ed. Run by hand:
//   test_turn_based <common> <gamestate> [save] --Framework.CD=data/cd.iso --Framework.Data=data
// With [save], the battle is also saved there at its start, to open it in the game with
// --Game.Load=<save>
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleunit.h"
#include "game/state/city/building.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/aequipmenttype.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemap.h"
#include "game/state/shared/aequipment.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include <chrono>
#include <cstdio>
#include <iostream>
#include <list>

using namespace OpenApoc;

static int failures = 0;

static void check(bool ok, const char *what)
{
	printf("%s: %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
	{
		failures++;
	}
}

int main(int argc, char **argv)
{
	config().addPositionalArgument("common", "Common gamestate to load");
	config().addPositionalArgument("gamestate", "Gamestate to load");
	config().addPositionalArgument("save", "Where to save the battle (optional)");
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
	auto common_name = config().getString("common");
	auto gamestate_name = config().getString("gamestate");
	if (common_name.empty() || gamestate_name.empty())
	{
		std::cerr << "Must provide common and gamestate\n";
		return EXIT_FAILURE;
	}
	Framework fw("OpenApoc", false);
	auto state = mksp<GameState>();
	if (!state->loadGame(common_name) || !state->loadGame(gamestate_name))
	{
		LogError("Failed to load gamestate");
		return EXIT_FAILURE;
	}
	config().set("OpenApoc.NewFeature.SeedRng", false);
	state->rng.seed(424242);
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();
	state->fillOrgStartingProperty();

	StateRef<Building> targetBuilding;
	for (auto &b : state->buildings)
	{
		if (!b.second->base && b.second->battle_map && b.second->owner != state->getPlayer())
		{
			targetBuilding = {state.get(), b.first};
			break;
		}
	}
	if (!targetBuilding)
	{
		LogError("No building with a battle map");
		return EXIT_FAILURE;
	}

	std::list<StateRef<Agent>> playerAgents;
	for (auto &a : state->agents)
	{
		if (a.second->type->role == AgentType::Role::Soldier &&
		    a.second->owner == state->getPlayer())
		{
			playerAgents.emplace_back(state.get(), a.first);
		}
	}
	if (playerAgents.empty())
	{
		LogError("No player soldier agents available");
		return EXIT_FAILURE;
	}
	StateRef<Vehicle> playerCraft;
	for (auto &v : state->vehicles)
	{
		if (v.second->owner == state->getPlayer())
		{
			playerCraft = {state.get(), v.first};
			break;
		}
	}
	if (!playerCraft)
	{
		LogError("No player vehicle available");
		return EXIT_FAILURE;
	}

	std::map<StateRef<AgentType>, int> aliens;
	aliens[{state.get(), "AGENTTYPE_ANTHROPOD"}] = 5;
	Battle::beginBattle(*state, false, state->getAliens(), playerAgents, &aliens, nullptr, nullptr,
	                    playerCraft, targetBuilding);
	if (!state->current_battle)
	{
		LogError("Battle::beginBattle failed to create a battle");
		return EXIT_FAILURE;
	}
	auto battle = state->current_battle;
	battle->setMode(Battle::Mode::TurnBased);
	Battle::enterBattle(*state);

	auto save_name = config().getString("save");
	if (!save_name.empty())
	{
		check(state->saveGame(save_name, true), "battle can be saved");
	}

	const auto player = state->getPlayer();
	sp<BattleUnit> soldier, alien;
	bool quarter = true, full = true;
	for (auto &u : battle->units)
	{
		auto &unit = u.second;
		if (!unit->isConscious())
		{
			continue;
		}
		const int tu = unit->agent->modified_stats.time_units;
		if (unit->owner == battle->currentActiveOrganisation)
		{
			full = full && tu == unit->initialTU;
		}
		else
		{
			quarter = quarter && tu == unit->initialTU / 4;
		}
		if (unit->owner == player && !soldier)
		{
			soldier = unit;
		}
		if (unit->owner == state->getAliens() && !alien)
		{
			alien = unit;
		}
	}
	check(soldier && alien, "battle has soldiers and aliens");
	if (!soldier || !alien)
	{
		return EXIT_FAILURE;
	}
	check(battle->currentActiveOrganisation == player, "player moves first");
	check(full, "active side starts with full time units");
	check(quarter, "other sides start with a quarter of their time units");

	// Costs
	const int savedTU = soldier->initialTU;
	soldier->initialTU = 80;
	check(soldier->getBodyStateChangeCost(BodyState::Standing, BodyState::Kneeling) == 8,
	      "kneeling costs a tenth of full time units");
	check(soldier->getBodyStateChangeCost(BodyState::Prone, BodyState::Standing) == 16,
	      "standing up from prone costs two steps");
	soldier->initialTU = 5;
	check(soldier->getPickupCost() == 1, "small costs are never free");
	soldier->initialTU = savedTU;
	bool weaponSeen = false, neverFree = true;
	for (auto &e : state->agent_equipment)
	{
		if (e.second->type != AEquipmentType::Type::Weapon || e.second->fire_delay <= 0)
		{
			continue;
		}
		AEquipment weapon;
		weapon.type = {state.get(), e.first};
		weapon.payloadType = weapon.type;
		weaponSeen = true;
		neverFree = neverFree && weapon.getFireCost(WeaponAimingMode::Auto, 10) >= 1;
	}
	check(weaponSeen && neverFree, "no weapon fires for free");

	// Morale
	auto &stats = soldier->agent->modified_stats;
	const int savedMorale = stats.morale;
	stats.morale = 31;
	soldier->updateMoraleTB(*state);
	check(soldier->moraleState == MoraleState::Normal && stats.morale == 31,
	      "morale above 30 keeps control");
	int broke = 0;
	for (int i = 0; i < 400; i++)
	{
		soldier->moraleState = MoraleState::Normal;
		stats.morale = 20;
		soldier->updateMoraleTB(*state);
		broke += soldier->moraleState != MoraleState::Normal;
	}
	// 21 of 41 rolls break a unit at morale 20
	check(broke > 150 && broke < 260, "about half of units at morale 20 break");
	soldier->moraleState = MoraleState::PanicFreeze;
	stats.morale = 15;
	soldier->updateMoraleTB(*state);
	check(soldier->moraleState == MoraleState::Normal && stats.morale == 55,
	      "a broken unit recovers above morale 30");
	soldier->moraleState = MoraleState::Normal;
	stats.morale = savedMorale;

	// A whole battle: the player passes each turn, the AI plays
	bool ordered = true;
	int turnsSeen = 0;
	auto lastOrg = battle->currentActiveOrganisation;
	unsigned ticks = 0;
	const unsigned maxTicks = TICKS_PER_SECOND * 60 * 20;
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(45);
	while (ticks < maxTicks && std::chrono::steady_clock::now() < deadline &&
	       battle->currentTurn < 5 && battle->missionEndTimer == 0)
	{
		if (battle->currentActiveOrganisation == player && battle->interruptUnits.empty() &&
		    battle->interruptQueue.empty())
		{
			battle->turnEndAllowed = true;
		}
		// Not Battle::update(): the AI needs the game's clock to move as well
		state->update(1);
		ticks++;
		if (battle->currentActiveOrganisation != lastOrg)
		{
			lastOrg = battle->currentActiveOrganisation;
			turnsSeen++;
		}
		for (auto &u : battle->units)
		{
			ordered = ordered && u.second->agent->modified_stats.time_units >= 0;
		}
	}
	printf("%d side changes, turn %d, %u ticks, mission end timer %u\n", turnsSeen,
	       battle->currentTurn, ticks, battle->missionEndTimer);
	check(battle->currentTurn >= 2 || battle->missionEndTimer > 0,
	      "turns keep passing, nobody gets stuck");
	check(turnsSeen > 0, "the turn goes to the other sides");
	check(ordered, "time units never become negative");

	printf("%d failures\n", failures);
	return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
