// Organisation events, vehicle purchases and police as in the original
// (doc/organisation-events-vehicles-spec.md)
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/shared/agent.h"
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
	state->fillOrgStartingProperty();
	return state;
}

int countVehicles(GameState &state, const UString &org, const UString &type)
{
	int count = 0;
	for (auto &[id, v] : state.vehicles)
	{
		if (v->owner.id == org && v->type.id == type && !v->crashed)
		{
			count++;
		}
	}
	return count;
}

// The organisation events' effects (spec 2.2)
void checkEvents()
{
	auto state = prepare();
	auto player = state->getPlayer();
	auto megapol = state->getOrganisation("ORG_MEGAPOL");
	auto marsec = state->getOrganisation("ORG_MARSEC");

	// An attack on an X-COM building does nothing
	auto playerBuilding = state->player_bases.begin()->second->building;
	megapol->current_relations[player] = -60.0f;
	Organisation::RaidMission(0, OrganisationRaid::Type::Attack, playerBuilding)
	    .execute(*state, state->current_city, megapol);
	check(megapol->getRelationTo(player) == -60.0f, "an attack on X-COM changes nothing");

	// An attack on another organisation: the victim -5, the attacker +2
	auto marsecBuilding = marsec->pickRandomBuilding(*state, state->current_city);
	marsec->current_relations[megapol] = 0.0f;
	megapol->current_relations[marsec] = -60.0f;
	Organisation::RaidMission(0, OrganisationRaid::Type::Attack, marsecBuilding)
	    .execute(*state, state->current_city, megapol);
	check(marsec->getRelationTo(megapol) == -5.0f,
	      format("the victim dislikes the attacker by 5, has {0}", marsec->getRelationTo(megapol)));
	check(megapol->getRelationTo(marsec) == -58.0f,
	      format("the attacker likes the victim by 2, has {0}", megapol->getRelationTo(marsec)));

	// A treaty: the victim's attitude moves by -50 - the attacker's, the attacker's goes to -45
	marsec->current_relations[megapol] = -70.0f;
	megapol->current_relations[marsec] = -60.0f;
	Organisation::RaidMission(0, OrganisationRaid::Type::Treaty, marsecBuilding)
	    .execute(*state, state->current_city, megapol);
	check(marsec->getRelationTo(megapol) == -60.0f,
	      format("treaty: the victim moves by 10, has {0}", marsec->getRelationTo(megapol)));
	check(megapol->getRelationTo(marsec) == -45.0f,
	      format("treaty: the attacker goes to -45, has {0}", megapol->getRelationTo(marsec)));
}

// Purchases spend a share of the funds within the caps (spec 3)
void checkPurchases()
{
	auto state = prepare();
	for (int hour = 0; hour < 24 * 7; hour++)
	{
		for (auto &[id, org] : state->organisations)
		{
			const int before = org->balance;
			org->purchaseVehicles(*state);
			if (before >= 0)
			{
				check(org->balance >= 0, format("{0} stays solvent after buying", id));
			}
			check(org->balance <= before, format("{0} does not gain by buying", id));
		}
	}
	check(countVehicles(*state, "ORG_MEGAPOL", "VEHICLETYPE_POLICE_HOVERCAR") <= 15,
	      "Megapol's police hovercars stay within 15");
	check(countVehicles(*state, "ORG_MEGAPOL", "VEHICLETYPE_GRIFFON_AFV") <= 1,
	      "Megapol's Griffons stay within 1");
	check(countVehicles(*state, "ORG_DIABLO", "VEHICLETYPE_HAWK_AIR_WARRIOR") <= 2,
	      "Diablo's Hawks stay within 2");
	check(countVehicles(*state, "ORG_MEGAPOL", "VEHICLETYPE_POLICE_HOVERCAR") >= 5,
	      "Megapol starts with 5 police hovercars");

	// Negative funds buy nothing and stay as they are
	auto diablo = state->getOrganisation("ORG_DIABLO");
	diablo->balance = -1000;
	diablo->purchaseVehicles(*state);
	check(diablo->balance == -1000, "negative funds buy nothing");
}

// A lost police vehicle is replaced later, up to 5 pending (spec 4)
void checkPolice()
{
	auto state = prepare();
	state->policeHovercarsPending = 4;
	for (auto &[id, v] : state->vehicles)
	{
		if (v->owner.id == "ORG_MEGAPOL" && v->type.id == "VEHICLETYPE_POLICE_HOVERCAR")
		{
			v->die(*state, true);
			break;
		}
	}
	check(state->policeHovercarsPending == 5, "a lost police hovercar is pending");
	state->policeHovercarsPending = 5;
	for (auto &[id, v] : state->vehicles)
	{
		if (v->owner.id == "ORG_MEGAPOL" && v->type.id == "VEHICLETYPE_POLICE_HOVERCAR" &&
		    !v->isDead())
		{
			v->die(*state, true);
			break;
		}
	}
	check(state->policeHovercarsPending == 5, "no more than 5 are pending");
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

	checkEvents();
	checkPurchases();
	checkPolice();

	if (failed)
	{
		return EXIT_FAILURE;
	}
	LogInfo("test_organisations passed");
	return EXIT_SUCCESS;
}
