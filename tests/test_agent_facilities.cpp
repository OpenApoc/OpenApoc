// Healing, training and repair as in the original (doc/healing-training-repair-spec.md)
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/facility.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/facilitytype.h"
#include "game/state/shared/agent.h"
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

// The first base, with exactly `count` finished facilities of each of the given types
StateRef<Base> setFacilities(GameState &state, const std::map<UString, int> &counts)
{
	StateRef<Base> base = {&state, state.player_bases.begin()->first};
	std::vector<sp<Facility>> kept;
	for (auto &f : base->facilities)
	{
		if (counts.find(f->type.id) == counts.end())
		{
			kept.push_back(f);
		}
	}
	base->facilities = kept;
	for (const auto &[type, count] : counts)
	{
		for (int i = 0; i < count; i++)
		{
			base->facilities.push_back(mksp<Facility>(StateRef<FacilityType>{&state, type}));
		}
	}
	return base;
}

// The X-COM staff living at the base, all made healthy and untrained
std::vector<sp<Agent>> staffAt(GameState &state, StateRef<Base> base)
{
	std::vector<sp<Agent>> staff;
	for (auto &[id, agent] : state.agents)
	{
		if (agent->owner == state.getPlayer() && agent->getHomeBaseIfThere() == base)
		{
			agent->modified_stats.health = agent->current_stats.health;
			agent->trainingAssignment = TrainingAssignment::None;
			agent->healingProgress = 0;
			agent->physicalTrainingProgress = 0;
			agent->psiTrainingProgress = 0;
			staff.push_back(agent);
		}
	}
	return staff;
}

void runDay(GameState &state)
{
	for (int i = 0; i < 48; i++)
	{
		state.updateAgentFacilities();
	}
	for (auto &[id, agent] : state.agents)
	{
		agent->updateDaily(state);
	}
}

// A medical bay heals one patient 20 a day; shared by 20, 10 each
void checkHealing()
{
	auto state = prepare();
	auto base = setFacilities(*state, {{"FACILITYTYPE_MEDICAL_BAY", 1}});
	auto staff = staffAt(*state, base);
	if (staff.size() < 20)
	{
		check(false, format("the base has 20 staff, has {0}", staff.size()));
		return;
	}
	auto patient = staff[0];
	const int maxHealth = patient->current_stats.health;
	patient->modified_stats.health = 1;
	runDay(*state);
	check(patient->modified_stats.health == std::min(maxHealth, 21),
	      format("one patient heals 20 a day, has {0}", patient->modified_stats.health));
	check(patient->healingProgress == 0, "healing progress is spent at midnight");

	for (int i = 0; i < 20; i++)
	{
		staff[i]->modified_stats.health = 1;
	}
	runDay(*state);
	check(patient->modified_stats.health == 11,
	      format("twenty patients heal 10 a day each, has {0}", patient->modified_stats.health));

	// Away from its base an agent gets nothing
	staff[1]->modified_stats.health = 1;
	auto home = staff[1]->homeBuilding;
	staff[1]->currentBuilding = {};
	state->updateAgentFacilities();
	check(staff[1]->healingProgress == 0, "no progress away from the home base");
	staff[1]->currentBuilding = home;

	setFacilities(*state, {{"FACILITYTYPE_MEDICAL_BAY", 0}});
	state->updateAgentFacilities();
	check(staff[1]->healingProgress == 0, "no progress without a medical bay");
}

// Training rolls only once 160 progress is reached by midnight
void checkTraining()
{
	auto state = prepare();
	auto base = setFacilities(*state, {{"FACILITYTYPE_TRAINING_AREA", 1}});
	auto staff = staffAt(*state, base);
	sp<Agent> trainee;
	for (auto &agent : staff)
	{
		if (agent->type->canTrain)
		{
			trainee = agent;
			break;
		}
	}
	if (!trainee)
	{
		check(false, "the base has an agent who can train");
		return;
	}
	trainee->trainingAssignment = TrainingAssignment::Physical;
	state->updateAgentFacilities();
	check(
	    trainee->physicalTrainingProgress == 20,
	    format("a lone trainee gains 20 a half hour, has {0}", trainee->physicalTrainingProgress));

	const auto before = trainee->current_stats;
	trainee->physicalTrainingProgress = 159;
	trainee->updateDaily(*state);
	check(trainee->physicalTrainingProgress == 159, "below 160 the progress is kept");
	check(trainee->current_stats.strength == before.strength &&
	          trainee->current_stats.reactions == before.reactions &&
	          trainee->current_stats.accuracy == before.accuracy,
	      "below 160 no stat rises");

	// Low stats rise for sure, high ones never
	trainee->current_stats.strength = 0;
	trainee->current_stats.reactions = 100;
	trainee->physicalTrainingProgress = 200;
	trainee->updateDaily(*state);
	check(trainee->physicalTrainingProgress == 0, "at 160 or more the progress is reset");
	check(trainee->current_stats.strength == 1, "strength 0 always rises");
	check(trainee->current_stats.reactions == 100, "reactions 100 never rise");

	// Psi defence stops at 99
	trainee->trainingAssignment = TrainingAssignment::Psi;
	trainee->initial_stats.psi_defence = 100;
	trainee->current_stats.psi_defence = 98;
	trainee->current_stats.psi_energy = 100;
	trainee->psiTrainingProgress = 160;
	trainee->updateDaily(*state);
	check(trainee->current_stats.psi_defence == 99,
	      format("psi defence stops at 99, has {0}", trainee->current_stats.psi_defence));
}

// Each repair bay gives 12 an hour, shared among the damaged craft docked at the base
void checkRepair()
{
	auto state = prepare();
	auto base = setFacilities(*state, {{"FACILITYTYPE_VEHICLE_REPAIR_BAY", 1}});
	std::vector<sp<Vehicle>> docked;
	for (auto &v : base->building->currentVehicles)
	{
		if (v->owner == state->getPlayer())
		{
			auto craft = v.getSp();
			craft->health = craft->getMaxHealth();
			docked.push_back(craft);
		}
	}
	if (docked.size() < 2)
	{
		check(false, format("the base has 2 craft, has {0}", docked.size()));
		return;
	}
	const int max0 = docked[0]->getMaxHealth();
	docked[0]->health = max0 - 30;
	state->current_city->repairVehicles(*state);
	check(docked[0]->health == max0 - 18,
	      format("a lone craft gets 12, has {0} of {1}", docked[0]->health, max0));

	const int max1 = docked[1]->getMaxHealth();
	docked[1]->health = max1 - 30;
	state->current_city->repairVehicles(*state);
	check(docked[0]->health == max0 - 12 && docked[1]->health == max1 - 24, "two craft get 6 each");

	docked[0]->health = max0 - 1;
	docked[1]->health = max1;
	state->current_city->repairVehicles(*state);
	check(docked[0]->health == max0, "repair stops at the maximum");

	// Organisations' vehicles are not repaired
	for (auto &[id, v] : state->vehicles)
	{
		if (v->owner != state->getPlayer() && v->currentBuilding)
		{
			v->health = v->getMaxHealth() - 30;
			state->current_city->repairVehicles(*state);
			check(v->health == v->getMaxHealth() - 30, "an organisation's vehicle is not repaired");
			break;
		}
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

	checkHealing();
	checkTraining();
	checkRepair();

	if (failed)
	{
		return EXIT_FAILURE;
	}
	LogInfo("test_agent_facilities passed");
	return EXIT_SUCCESS;
}
