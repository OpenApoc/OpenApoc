// Research rules of the original (doc/research-spec.md)
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/facility.h"
#include "game/state/city/research.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/vehicletype.h"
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

StateRef<Lab> findLab(sp<GameState> state, ResearchTopic::Type type)
{
	for (auto &facility : state->current_base->facilities)
	{
		if (facility->lab && facility->lab->type == type)
		{
			return {state.get(), facility->lab};
		}
	}
	return {};
}

StateRef<Agent> findAgent(sp<GameState> state, AgentType::Role role)
{
	for (auto &agent : state->agents)
	{
		if (agent.second->owner == state->getPlayer() && agent.second->type->role == role &&
		    agent.second->homeBuilding == state->current_base->building &&
		    !agent.second->isAssignedToLab())
		{
			return {state.get(), agent.first};
		}
	}
	return {};
}

void assign(StateRef<Lab> lab, StateRef<Agent> agent)
{
	agent->lab_assigned = lab;
	lab->assigned_agents.push_back(agent);
}

// The table's topic rules: "any" is kept, and the patch adds no second list
void checkTopicRules()
{
	auto state = prepare();
	for (auto id : {"RESEARCH_THE_ALIEN_GENETIC_STRUCTURE", "RESEARCH_ADVANCED_SECURITY_STATION",
	                "RESEARCH_ADVANCED_QUANTUM_PHYSICS_LAB"})
	{
		auto &research = state->research.topics[id]->dependencies.research;
		check(research.size() == 1, format("{0} has one topic list", id));
		check(!research.empty() && research.front().type == ResearchDependency::Type::Any &&
		          research.front().topics.size() == 3,
		      format("{0} needs any of three topics", id));
	}
	auto &lifeCycle = state->research.topics["RESEARCH_THE_ALIEN_LIFE_CYCLE"];
	bool needsGenetics = false;
	for (auto &d : lifeCycle->dependencies.research)
	{
		needsGenetics |= d.topics.count({state.get(), "RESEARCH_THE_ALIEN_GENETIC_STRUCTURE"}) > 0;
	}
	check(needsGenetics, "The Alien Life Cycle needs The Alien Genetic Structure");
	check(!state->research.topics["RESEARCH_DIMENSION_SHIFTER"]->hidden,
	      "Dimension Shifter can be researched");
}

// Each alien building's topic is the record of its function; they come in the order they open
void checkAlienBuildings()
{
	auto state = prepare();
	for (int i = 0; i < 10; i++)
	{
		auto topic = state->research.topics[format("RESEARCH_ALIEN_BUILDING_{0}", i)];
		check(topic && topic->man_hours == 30000u + 2000u * i,
		      format("Alien building {0} takes {1} man-hours", i, 30000 + 2000 * i));
	}
	for (auto &b : state->cities["CITYMAP_ALIEN"]->buildings)
	{
		if (b->accessTopic.id == "RESEARCH_ALIEN_BUILDING_0")
		{
			check(b->function.id == "BUILDINGFUNCTION_SLEEPING_CHAMBER",
			      "The first alien building is the Sleeping Chamber");
		}
	}
}

// A Probe or Scout wreck gives only its UFO type topic
void checkUfoUnlocks()
{
	auto state = prepare();
	check(state->vehicle_types["VEHICLETYPE_ALIEN_PROBE"]->researchUnlock.size() == 1,
	      "The Probe opens only its UFO type");
	check(state->vehicle_types["VEHICLETYPE_ALIEN_TRANSPORTER"]->researchUnlock.size() == 4,
	      "The Transporter opens the alien craft topics too");
}

// Items are used up when a scientist starts, with the remains given at once
void checkStartUsesItems()
{
	auto state = prepare();
	auto base = state->current_base;
	auto lab = findLab(state, ResearchTopic::Type::BioChem);
	auto agent = findAgent(state, AgentType::Role::BioChemist);
	check(lab && agent, "A biochemistry lab and a biochemist at the base");
	if (!lab || !agent)
	{
		return;
	}
	base->inventoryBioEquipment["AEQUIPMENTTYPE_MULTIWORM_ALIVE"] = 1;
	base->inventoryBioEquipment["AEQUIPMENTTYPE_MULTIWORM_DEAD"] = 0;
	base->inventoryBioEquipment["AEQUIPMENTTYPE_HYPERWORM_ALIVE"] = 0;
	StateRef<ResearchTopic> topic = {state.get(), "RESEARCH_MULTIWORM"};
	Lab::setResearch(lab, topic, state);
	Lab::startProjects(*state);
	check(base->inventoryBioEquipment["AEQUIPMENTTYPE_MULTIWORM_ALIVE"] == 1,
	      "Nothing is used up without a scientist");
	assign(lab, agent);
	Lab::startProjects(*state);
	check(base->inventoryBioEquipment["AEQUIPMENTTYPE_MULTIWORM_ALIVE"] == 0,
	      "The Multiworm is used up");
	check(base->inventoryBioEquipment["AEQUIPMENTTYPE_MULTIWORM_DEAD"] == 1,
	      "The dead Multiworm is there at the start");
	check(base->inventoryBioEquipment["AEQUIPMENTTYPE_HYPERWORM_ALIVE"] == 4,
	      "The Multiworm leaves four Hyperworms");
	check(topic->started && topic->man_hours_progress == 1, "The topic has started");

	auto physics = findLab(state, ResearchTopic::Type::Physics);
	auto physicist = findAgent(state, AgentType::Role::Physicist);
	check(physics && physicist, "A physics lab and a physicist at the base");
	if (!physics || !physicist)
	{
		return;
	}
	base->inventoryVehicleEquipment["VEQUIPMENTTYPE_LIGHT_DISRUPTOR_BEAM"] = 1;
	base->inventoryVehicleEquipment["VEQUIPMENTTYPE_HEAVY_DISRUPTOR_BEAM"] = 1;
	StateRef<ResearchTopic> beam = {state.get(), "RESEARCH_LIGHT_DISRUPTOR_BEAM"};
	check(beam->dependencies.satisfied(base), "Light Disruptor Beam is available");
	assign(physics, physicist);
	Lab::setResearch(physics, beam, state);
	Lab::startProjects(*state);
	check(base->inventoryVehicleEquipment["VEQUIPMENTTYPE_LIGHT_DISRUPTOR_BEAM"] == 0 &&
	          base->inventoryVehicleEquipment["VEQUIPMENTTYPE_HEAVY_DISRUPTOR_BEAM"] == 1,
	      "The first beam listed in store is used up");
	base->inventoryVehicleEquipment["VEQUIPMENTTYPE_HEAVY_DISRUPTOR_BEAM"] = 0;
	check(!state->research.topics["RESEARCH_MEDIUM_DISRUPTOR_BEAM"]->dependencies.items.satisfied(
	          base),
	      "Medium Disruptor Beam needs a beam in store");
}

// A wounded scientist does not work, and there is no research in the alien dimension
void checkWhoWorks()
{
	auto state = prepare();
	auto lab = findLab(state, ResearchTopic::Type::BioChem);
	auto agent = findAgent(state, AgentType::Role::BioChemist);
	if (!lab || !agent)
	{
		check(false, "A biochemistry lab and a biochemist at the base");
		return;
	}
	assign(lab, agent);
	check(lab->getTotalSkill() > 0, "A healthy scientist works");
	agent->modified_stats.health = agent->current_stats.health - 1;
	check(lab->getTotalSkill() == 0, "A wounded scientist does not work");
	agent->modified_stats.health = agent->current_stats.health;

	auto physics = findLab(state, ResearchTopic::Type::Physics);
	auto physicist = findAgent(state, AgentType::Role::Physicist);
	if (!physics || !physicist)
	{
		check(false, "A physics lab and a physicist at the base");
		return;
	}
	assign(physics, physicist);
	StateRef<ResearchTopic> topic = {state.get(), "RESEARCH_DIMENSION_GATES"};
	Lab::setResearch(physics, topic, state);
	Lab::startProjects(*state);
	auto progress = topic->man_hours_progress;
	state->current_city = {state.get(), "CITYMAP_ALIEN"};
	state->updateEndOfHour();
	check(topic->man_hours_progress == progress, "No research while in the alien dimension");
	state->current_city = {state.get(), "CITYMAP_HUMAN"};
	state->updateEndOfHour();
	check(topic->man_hours_progress > progress, "Research goes on in Mega-Primus");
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

	checkTopicRules();
	checkAlienBuildings();
	checkUfoUnlocks();
	checkStartUsesItems();
	checkWhoWorks();

	if (failed)
	{
		return EXIT_FAILURE;
	}
	LogInfo("test_research passed");
	return EXIT_SUCCESS;
}
