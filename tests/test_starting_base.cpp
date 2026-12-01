// Verifies starting base placement, campaign property and save compatibility.
#include "framework/configfile.h"
#include "framework/framework.h"
#include "game/state/city/building.h"
#include "game/state/city/facility.h"
#include "game/state/city/startingbaselayout.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vequipment.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/baselayout.h"
#include "game/state/savemanager.h"
#include "game/state/shared/aequipment.h"
#include "game/state/shared/organisation.h"
#include <algorithm>
#include <cstdlib>
#include <set>
#include <stdexcept>

namespace OpenApoc
{
namespace
{

void check(bool condition, const char *message)
{
	if (!condition)
	{
		throw std::runtime_error(message);
	}
}

// Use the same seed to compare the standard and customized starts.
sp<GameState> prepare(int difficulty)
{
	auto state = mksp<GameState>();
	state->difficulty = difficulty;
	state->rng.seed(12345);
	state->loadMods();
	state->startGame();
	state->initState();
	return state;
}

using Equipment = std::multiset<UString>;

struct PlayerProperty
{
	std::multiset<std::pair<AgentType::Role, Equipment>> agents;
	std::multiset<std::pair<UString, Equipment>> vehicles;
};

// Compare personnel and equipment without relying on names or generated IDs.
PlayerProperty property(GameState &state)
{
	PlayerProperty result;
	for (const auto &[id, agent] : state.agents)
	{
		if (agent->owner != state.getPlayer())
		{
			continue;
		}
		check(agent->homeBuilding == state.current_base->building, "Agent has wrong home base");
		Equipment equipment;
		for (const auto &item : agent->equipment)
		{
			equipment.insert(item->type.id);
		}
		result.agents.emplace(agent->type->role, std::move(equipment));
	}
	for (const auto &[id, vehicle] : state.vehicles)
	{
		if (vehicle->owner != state.getPlayer())
		{
			continue;
		}
		check(vehicle->homeBuilding == state.current_base->building, "Vehicle has wrong home base");
		Equipment equipment;
		for (const auto &item : vehicle->equipment)
		{
			equipment.insert(item->type.id);
		}
		result.vehicles.emplace(vehicle->type.id, std::move(equipment));
	}
	return result;
}

// Verify the starting allocation and the links to the campaign's real labs.
void checkFacilities(GameState &state)
{
	const auto base = state.current_base;
	check(static_cast<bool>(base), "Missing starting base");
	check(base->building->base == base && base->building->owner == state.getPlayer(),
	      "Wrong building ownership or base link");
	std::map<UString, unsigned> counts;
	std::set<UString> labs;
	for (const auto &facility : base->facilities)
	{
		++counts[facility->type.id];
		check(facility->buildTime == 0, "Starting facility must already be built");
		switch (facility->type->capacityType)
		{
			case FacilityType::Capacity::Chemistry:
				check(facility->lab && facility->lab->type == ResearchTopic::Type::BioChem,
				      "Incorrect biochemistry lab");
				break;
			case FacilityType::Capacity::Physics:
				check(facility->lab && facility->lab->type == ResearchTopic::Type::Physics,
				      "Incorrect physics lab");
				break;
			case FacilityType::Capacity::Workshop:
				check(facility->lab && facility->lab->type == ResearchTopic::Type::Engineering,
				      "Incorrect workshop");
				break;
			default:
				check(!facility->lab, "Unexpected lab reference");
				break;
		}
		if (facility->lab)
		{
			check(labs.insert(facility->lab.id).second, "Duplicate lab reference");
		}
	}
	auto expected = state.initial_facilities;
	++expected[Base::ACCESS_LIFT_ID];
	check(counts == expected, "Starting facility counts differ");
	check(labs.size() == state.research.labs.size(), "Unused lab in campaign state");
	auto lift = base->getFacility(base->building->base_layout->baseLift);
	check(lift && lift->type.id == Base::ACCESS_LIFT_ID, "Original access lift is missing");
}

// Confirm that ordinary construction after startup keeps its costs and delays.
void checkConstruction(GameState &state)
{
	StateRef<FacilityType> type{&state, "FACILITYTYPE_LIVING_QUARTERS"};
	auto base = state.current_base;
	for (int x = 0; x < Base::SIZE; ++x)
	{
		for (int y = 0; y < Base::SIZE; ++y)
		{
			if (base->canBuildFacility(type, {x, y}) != Base::BuildError::NoError)
			{
				continue;
			}
			const auto balance = state.getPlayer()->balance;
			base->buildFacility(state, type, {x, y});
			check(state.getPlayer()->balance == balance - type->buildCost,
			      "Later construction did not charge the normal price");
			check(base->getFacility({x, y})->buildTime == type->buildTime && type->buildTime > 0,
			      "Later construction did not use the normal build time");
			return;
		}
	}
	throw std::runtime_error("No free tile to test later construction");
}

// A committed layout must support assignment and completion of lab work.
void checkLabWork(const sp<GameState> &state)
{
	for (const auto &[id, lab] : state->research.labs)
	{
		const auto role =
		    lab->type == ResearchTopic::Type::Engineering
		        ? AgentType::Role::Engineer
		        : (lab->type == ResearchTopic::Type::Physics ? AgentType::Role::Physicist
		                                                     : AgentType::Role::BioChemist);
		auto agent = std::find_if(
		    state->agents.begin(), state->agents.end(), [&](const auto &a)
		    { return a.second->owner == state->getPlayer() && a.second->type->role == role; });
		check(agent != state->agents.end(), "Missing starting staff for lab");
		StateRef<Lab> labRef{state.get(), id};
		lab->assigned_agents.emplace_back(state.get(), agent->first);
		agent->second->lab_assigned = labRef;
		auto topic = mksp<ResearchTopic>();
		topic->type = lab->type;
		topic->man_hours = 1;
		const auto topicId = "RESEARCH_TEST_STARTING_" + id;
		state->research.topics[topicId] = topic;
		if (lab->type == ResearchTopic::Type::Engineering)
		{
			auto &inventory = state->current_base->inventoryVehicleEquipment;
			check(!inventory.empty(), "No equipment type to use for test manufacture");
			auto item = inventory.begin();
			topic->itemId = item->first;
			const auto quantity = item->second;
			Lab::setResearch(labRef, {state.get(), topicId}, state);
			Lab::update(TICKS_PER_HOUR, labRef, state);
			check(item->second == quantity + 1, "Starting workshop did not manufacture an item");
		}
		else
		{
			Lab::setResearch(labRef, {state.get(), topicId}, state);
			Lab::update(TICKS_PER_HOUR, labRef, state);
			check(topic->isComplete(), "Starting lab did not complete research");
		}
	}
}

// Round-trip a customized base through the existing campaign save format.
void checkSave(const sp<GameState> &state)
{
	const UString name = "Test Custom Starting Base";
	SaveManager saves;
	check(saves.newSaveGame(name, state), "Saving custom campaign failed");
	auto metadata = saves.getSaveGameIfExists(name);
	check(metadata.has_value(), "Custom campaign save is absent");
	auto restored = mksp<GameState>();
	saves.loadGame(*metadata, restored).get();
	check(restored->current_base &&
	          state->current_base->building.id == restored->current_base->building.id,
	      "Restored campaign has the wrong starting site");
	check(restored->getPlayer()->balance == state->getPlayer()->balance &&
	          restored->gameTime.getTicks() == state->gameTime.getTicks(),
	      "Restored campaign has the wrong balance or time");
	checkFacilities(*restored);
	for (const auto &facility : state->current_base->facilities)
	{
		auto savedFacility = restored->current_base->getFacility(facility->pos);
		check(savedFacility && savedFacility->type.id == facility->type.id &&
		          savedFacility->pos == facility->pos && savedFacility->lab.id == facility->lab.id,
		      "A placed facility changed after loading");
	}
	check(saves.deleteGame(mksp<SaveMetadata>(*metadata)), "Unable to clean up test save");
}

// Ensure a modded layout that cannot fit the rooms fails without leaving a partial plan.
void checkUnplaceable()
{
	GameState state;
	auto lift = mksp<FacilityType>();
	lift->size = 1;
	state.facility_types[Base::ACCESS_LIFT_ID] = lift;
	auto room = mksp<FacilityType>();
	room->size = 2;
	state.facility_types["FACILITYTYPE_TEST"] = room;
	state.initial_facilities["FACILITYTYPE_TEST"] = 1;
	BaseLayout rules;
	rules.baseCorridors.insert({{0, 0}, {8, 1}});
	StartingBaseLayout layout(state, rules);
	check(!layout.autoPlace() && !layout.randomPlace(state) && !layout.complete(),
	      "An unplaceable room was accepted");
	check(state.research.labs.empty(), "An impossible layout created labs");
}

// Try each location choice and compare its starting property against the standard start.
void testDifficulty(int difficulty)
{
	auto normal = prepare(difficulty);
	check(normal->fillPlayerStartingProperty(), "Standard new game could not start");
	checkFacilities(*normal);
	const auto normalProperty = property(*normal);
	const std::vector<UString> functions{"BUILDINGFUNCTION_SLUMS", "BUILDINGFUNCTION_WAREHOUSE",
	                                     ""};
	for (const auto &function : functions)
	{
		auto state = prepare(difficulty);
		const auto ticks = state->gameTime.getTicks();
		const auto money = state->getPlayer()->balance;
		const auto agentCount = state->agents.size();
		const auto vehicleCount = state->vehicles.size();
		const auto labCount = state->research.labs.size();
		StateRef<Building> chosen;
		for (auto building : state->getStartingBaseBuildings())
		{
			check(!building->initialInfiltration, "Initial infiltration was ignored");
			if ((function.empty() || building->function.id == function) && !chosen)
			{
				StartingBaseLayout layout(*state, *building->base_layout);
				if (layout.autoPlace())
				{
					chosen = building;
				}
			}
		}
		check(static_cast<bool>(chosen), "No eligible starting site in this category");
		StartingBaseLayout layout(*state, *chosen->base_layout);
		check(layout.autoPlace(), "Auto Layout could not fit the starting facilities");
		std::vector<std::pair<StateRef<FacilityType>, Vec2<int>>> solution;
		for (const auto &room : layout.getPreview().facilities)
		{
			if (room->type.id != Base::ACCESS_LIFT_ID)
			{
				solution.emplace_back(room->type, room->pos);
			}
		}
		layout.reset();
		check(!layout.complete(), "Reset left a completed layout");
		check(!layout.remove(chosen->base_layout->baseLift), "Access lift was removable");
		for (const auto &[type, pos] : solution)
		{
			check(!layout.place(type, {-1, 0}), "Out-of-bounds room was accepted");
			check(!layout.place(type, chosen->base_layout->baseLift), "Overlapping room accepted");
			check(layout.place(type, pos), "A valid manual placement was rejected");
		}
		check(layout.remove(solution.front().second) == solution.front().first &&
		          !layout.complete(),
		      "Removal did not return a facility to the list");
		check(layout.place(solution.front().first, solution.front().second) && layout.complete(),
		      "The removed room could not be placed again");
		check(state->player_bases.empty() && state->agents.size() == agentCount &&
		          state->vehicles.size() == vehicleCount &&
		          state->research.labs.size() == labCount && state->gameTime.getTicks() == ticks &&
		          state->getPlayer()->balance == money,
		      "Planning mutated the campaign");
		check(state->fillPlayerStartingProperty(chosen, layout), "Could not apply the layout");
		checkFacilities(*state);
		check(state->getPlayer()->balance == money && money == normal->getPlayer()->balance,
		      "Starting balance changed");
		const auto assigned = property(*state);
		check(assigned.agents == normalProperty.agents &&
		          assigned.vehicles == normalProperty.vehicles,
		      "Custom start changed personnel, transport or equipment");
		const auto base = state->current_base;
		const auto normalBase = normal->current_base;
		check(base->inventoryAgentEquipment == normalBase->inventoryAgentEquipment &&
		          base->inventoryVehicleEquipment == normalBase->inventoryVehicleEquipment &&
		          base->inventoryVehicleAmmo == normalBase->inventoryVehicleAmmo,
		      "Custom start changed base inventory");
		if (difficulty == 0 && function.empty())
		{
			state->fillOrgStartingProperty();
			checkSave(state);
			checkConstruction(*state);
			checkLabWork(state);
		}
		LogInfo("Starting base checks passed for difficulty {0}, location {1}", difficulty,
		        function.empty() ? "Random" : function);
	}
}

} // namespace
} // namespace OpenApoc

int main(int argc, char **argv)
{
	using namespace OpenApoc;
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
	try
	{
		Framework framework("OpenApoc", false);
		framework.setupModDataPaths();
		checkUnplaceable();
		for (int difficulty = 0; difficulty < 5; ++difficulty)
		{
			testDifficulty(difficulty);
		}
		return EXIT_SUCCESS;
	}
	catch (const std::exception &e)
	{
		LogError("Starting base test failed: {0}", e.what());
		return EXIT_FAILURE;
	}
}
