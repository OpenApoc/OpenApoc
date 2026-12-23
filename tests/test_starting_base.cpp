// Verifies starting base placement, campaign property and save compatibility.
#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/options.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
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
#include <limits>
#include <random>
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
void checkFacilities(GameState &state, bool planned)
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
	// The upstream retry path may leave labs from unsuccessful layouts.
	if (planned)
	{
		check(labs.size() == state.research.labs.size(), "Unused lab in planned campaign");
	}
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
	checkFacilities(*restored, true);
	for (const auto &facility : state->current_base->facilities)
	{
		auto savedFacility = restored->current_base->getFacility(facility->pos);
		check(savedFacility && savedFacility->type.id == facility->type.id &&
		          savedFacility->pos == facility->pos && savedFacility->lab.id == facility->lab.id,
		      "A placed facility changed after loading");
	}
	check(saves.deleteGame(mksp<SaveMetadata>(*metadata)), "Unable to clean up test save");
}

void checkUnplaceable()
{
	GameState state;
	auto lift = mksp<FacilityType>();
	lift->size = 1;
	lift->fixed = true;
	state.facility_types[Base::ACCESS_LIFT_ID] = lift;
	const UString roomId = "FACILITYTYPE_TEST";
	auto room = mksp<FacilityType>();
	room->size = 2;
	state.facility_types[roomId] = room;
	state.initial_facilities[roomId] = 1;
	BaseLayout rules;
	rules.baseCorridors.emplace(0, 0, 8, 1);
	StartingBaseLayout layout(state, rules);
	check(layout.isValid() && !layout.autoPlace() && !layout.complete(),
	      "An unplaceable room was accepted");

	state.initial_facilities[roomId] = std::numeric_limits<unsigned>::max();
	StartingBaseLayout tooMany(state, rules);
	check(!tooMany.isValid() && !tooMany.autoPlace() && !tooMany.complete(),
	      "Excessive room count overflowed the available area");
	rules.baseCorridors.clear();
	StartingBaseLayout missingLift(state, rules);
	check(!missingLift.isValid() && !missingLift.autoPlace(),
	      "A lift outside the available grid was accepted");
	check(state.research.labs.empty(), "An impossible layout created labs");
}

StartingBasePlan placedRooms(const GameState &state)
{
	StartingBasePlan plan;
	for (const auto &room : state.current_base->facilities)
	{
		plan.emplace_back(room->type.id, room->pos);
	}
	return plan;
}

// The first week's UFOs are made at game start, before any building has counted its tiles
void checkFirstWeekUfos()
{
	auto state = prepare(0);
	const auto aliens = state->getAliens();
	const bool anyUfo =
	    std::any_of(state->vehicles.begin(), state->vehicles.end(),
	                [&aliens](const auto &entry) { return entry.second->owner == aliens; });
	check(anyUfo, "No UFOs at game start");
}

void checkSiteData()
{
	auto state = prepare(0);
	const auto original = state->getStartingBaseBuildings();
	check(!original.empty(), "No buildings to test");
	auto city = state->cities.at("CITYMAP_HUMAN");
	const UString newId = Building::getPrefix() + "TEST_START_SITE";
	auto extra = mksp<Building>();
	extra->name = original.front()->name;
	extra->base_layout = original.front()->base_layout;
	extra->city = original.front()->city;
	extra->owner = original.front()->owner;
	// The initCity-derived members: a real building gets these from its
	// own exit scenery, which this synthetic one does not have.
	extra->crewQuarters = original.front()->crewQuarters;
	extra->carEntranceLocation = original.front()->carEntranceLocation;
	extra->landingPadLocations = original.front()->landingPadLocations;
	city->buildings.emplace_back(state.get(), newId);
	state->buildings[newId] = extra;
	auto eligible = state->getStartingBaseBuildings();
	check(eligible.size() == original.size() + 1, "New modded building missing");
	extra->initialInfiltration = true;
	check(state->getStartingBaseBuildings().size() == original.size(),
	      "A building with initial infiltration was listed");
	extra->initialInfiltration = false;
	check(state->fillPlayerStartingProperty(newId) && state->current_base->building.id == newId,
	      "A building sharing another site's name was not selected by ID");
}

void checkManualPlan(GameState &state, const StateRef<Building> &building,
                     const StartingBasePlan &solution)
{
	const auto ticks = state.gameTime.getTicks();
	const auto rng = state.rng;
	const auto money = state.getPlayer()->balance;
	const auto agents = state.agents.size();
	const auto vehicles = state.vehicles.size();
	const auto labs = state.research.labs.size();
	StartingBaseLayout layout(state, *building->base_layout);
	check(!layout.complete(), "Reset left a completed layout");
	check(layout.remove(building->base_layout->baseLift).empty(), "Access lift was removable");
	check(!layout.place("FACILITYTYPE_UNKNOWN", {0, 0}), "Unknown facility ID was accepted");
	for (const auto &[id, pos] : solution)
	{
		check(!layout.place(id, {-1, 0}), "Negative position was accepted");
		check(!layout.place(id, {std::numeric_limits<int>::max(), 0}),
		      "Overflowing position was accepted");
		check(!layout.place(id, building->base_layout->baseLift), "Overlapping room accepted");
		check(layout.place(id, pos), "A valid manual placement was rejected");
	}
	const auto &[id, pos] = solution.front();
	check(layout.complete(), "Manual plan did not complete");
	check(!layout.place(id, pos), "A depleted allocation allowed another room");
	check(layout.remove(pos) == id && !layout.complete(), "Remove did not return a room");
	check(layout.remove(pos).empty(), "A second removal returned another room");
	check(!state.fillPlayerStartingProperty(building.id, &layout.getPlan()),
	      "An incomplete plan began the campaign");
	check(layout.place(id, pos) && layout.complete(), "Could not replace the removed room");
	auto invalid = layout.getPlan();
	invalid.back().second = building->base_layout->baseLift;
	check(!state.fillPlayerStartingProperty(building.id, &invalid),
	      "A plan intersecting the lift began the campaign");
	invalid.back().first = "FACILITYTYPE_UNKNOWN";
	check(!state.fillPlayerStartingProperty(building.id, &invalid),
	      "A plan with an unknown facility began the campaign");
	layout.reset();
	check(!layout.complete() && layout.getPlan().empty(), "Reset did not clear the plan");
	check(state.player_bases.empty() && state.agents.size() == agents &&
	          state.vehicles.size() == vehicles && state.research.labs.size() == labs &&
	          state.gameTime.getTicks() == ticks && state.getPlayer()->balance == money &&
	          state.rng == rng,
	      "Editing, cancellation or validation mutated campaign property");
}

void testDifficulty(int difficulty)
{
	auto normal = prepare(difficulty);
	const auto normalSites = normal->getStartingBaseBuildings();
	check(normalSites.size() > 1, "Too few eligible sites");
	auto rng = normal->rng;
	std::uniform_int_distribution<int> pick(0, normalSites.size() - 1);
	const auto randomSite = normalSites[pick(rng)].id;
	check(normal->fillPlayerStartingProperty(), "Standard new game could not start");
	check(normal->current_base->building.id == randomSite, "Original random site draw changed");
	checkFacilities(*normal, false);
	const auto normalProperty = property(*normal);
	const auto normalPlan = placedRooms(*normal);

	// Each row exercises a dispatch path after loading the same difficulty and mods.
	struct Mode
	{
		bool chooseLocation;
		bool customLayout;
		bool random;
	};
	const Mode modes[] = {{false, true, true},
	                      {true, false, true},
	                      {true, true, true},
	                      {true, false, false},
	                      {true, true, false}};
	for (const auto &mode : modes)
	{
		auto state = prepare(difficulty);
		const auto money = state->getPlayer()->balance;
		const auto candidates = state->getStartingBaseBuildings();
		if (mode.customLayout)
		{
			const auto chosen = mode.random ? state->pickStartingBaseBuilding() : candidates.back();
			if (mode.random)
			{
				check(chosen.id == randomSite && state->rng == rng,
				      "Layout preview used a different random building draw");
			}
			StartingBaseLayout layout(*state, *chosen->base_layout);
			check(layout.autoPlace(), "Auto Layout could not fit the starting facilities");
			const auto solution = layout.getPlan();
			checkManualPlan(*state, chosen, solution);
			check(state->fillPlayerStartingProperty(chosen.id, &solution), "Could not apply plan");
			check(state->current_base->building.id == chosen.id, "Plan used the wrong site");
			for (const auto &[id, pos] : solution)
			{
				const auto room = state->current_base->getFacility(pos);
				check(room && room->type.id == id && room->pos == pos,
				      "Confirmed plan was not built");
			}
		}
		else if (mode.random)
		{
			check(state->fillPlayerStartingProperty(), "Random location could not start");
			check(state->current_base->building.id == randomSite && state->rng == normal->rng &&
			          placedRooms(*state) == normalPlan,
			      "Random without layout diverged from the standard start");
		}
		else
		{
			const auto &chosen = candidates.back();
			check(state->fillPlayerStartingProperty(chosen.id), "Selected site could not start");
			check(state->current_base->building.id == chosen.id, "Wrong selected site");
		}
		checkFacilities(*state, mode.customLayout);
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
		          base->inventoryVehicleAmmo == normalBase->inventoryVehicleAmmo &&
		          base->inventoryBioEquipment == normalBase->inventoryBioEquipment,
		      "Custom start changed base inventory");
		if (difficulty == 0 && mode.chooseLocation && mode.customLayout && !mode.random)
		{
			state->fillOrgStartingProperty();
			checkSave(state);
			checkConstruction(*state);
			checkLabWork(state);
		}
		LogInfo(
		    "Starting base checks passed for difficulty {0}, location {1}, layout {2}, random {3}",
		    difficulty, mode.chooseLocation, mode.customLayout, mode.random);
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
		check(!Options::chooseStartingBaseLocation.get() &&
		          !Options::customStartingBaseLayout.get(),
		      "New campaign options must default to off");
		checkUnplaceable();
		checkSiteData();
		checkFirstWeekUfos();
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
