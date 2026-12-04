#include "game/state/city/building.h"
#include "framework/configfile.h"
#include "framework/framework.h"
#include "game/state/city/agentmission.h"
#include "game/state/city/base.h"
#include "game/state/city/city.h"
#include "game/state/city/scenery.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gameevent.h"
#include "game/state/gamestate.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/city/scenerytiletype.h"
#include "game/state/shared/organisation.h"

// Uncomment to make cargo system output warnings
#define DEBUG_VERBOSE_CARGO_SYSTEM

namespace OpenApoc
{

template <>
sp<BuildingFunction> StateObject<BuildingFunction>::get(const GameState &state, const UString &id)
{
	auto it = state.building_functions.find(id);
	if (it == state.building_functions.end())
	{
		LogError("No building_function matching ID \"{0}\"", id);
		return nullptr;
	}
	return it->second;
}

template <> const UString &StateObject<BuildingFunction>::getPrefix()
{
	static const UString prefix = "BUILDINGFUNCTION_";
	return prefix;
}
template <> const UString &StateObject<BuildingFunction>::getTypeName()
{
	static const UString name = "BuildingFunction";
	return name;
}

template <> sp<Building> StateObject<Building>::get(const GameState &state, const UString &id)
{
	auto it = state.buildings.find(id);
	if (it == state.buildings.end())
	{
		LogError("No building type matching ID \"{0}\"", id);
		return nullptr;
	}
	return it->second;
}

template <> const UString &StateObject<Building>::getPrefix()
{
	static UString prefix = "BUILDING_";
	return prefix;
}
template <> const UString &StateObject<Building>::getTypeName()
{
	static UString name = "Building";
	return name;
}

template <>
const UString &StateObject<Building>::getId(const GameState &state, const sp<Building> ptr)
{
	static const UString emptyString = "";
	for (auto &b : state.buildings)
	{
		if (b.second == ptr)
			return b.first;
	}
	LogError("No building matching pointer {0:p}", static_cast<void *>(ptr.get()));
	return emptyString;
}

bool Building::hasAliens() const
{
	if (!preset_crew.empty())
	{
		return true;
	}
	for (auto &pair : current_crew)
	{
		if (pair.second > 0)
		{
			return true;
		}
	}
	return false;
}

void Building::initBuilding(GameState &state)
{
	// Initialize economy data, done in the map/city editor or when game starts for the first time
	// Not on save/load, that's why values are serialized
	currentWage = city->civilianSalary;
	maximumWorkforce = countActiveTiles() * function->workersPerTile / 2;
	currentWorkforce = maximumWorkforce * 70 / 100;
	maintenanceCosts = randBoundsInclusive(state.rng, 90, 110) * function->baseCost / 100;
	incomePerCapita = randBoundsInclusive(state.rng, 90, 110) * function->baseIncome / 100;
	investment = function->investmentValue;
	prestige = function->prestige;
}

void Building::updateWorkforce()
{
	maximumWorkforce = countActiveTiles() * function->workersPerTile / 2;
	if (maximumWorkforce < currentWorkforce)
	{
		city->populationUnemployed -= currentWorkforce - maximumWorkforce;
		currentWorkforce = maximumWorkforce;
	}
}

int Building::calculateIncome() const
{
	return currentWorkforce * (incomePerCapita - currentWage) - maintenanceCosts;
}

unsigned Building::countActiveTiles() const
{
	unsigned relevantTiles = 0;
	for (const auto &p : buildingParts)
	{
		const auto tile = city->map->getTile(p);
		if (tile && tile->presentScenery && tile->presentScenery->type->isBuildingPart)
		{
			relevantTiles++;
		}
	}
	return relevantTiles;
}

int Building::currentStructure() const
{
	int structure = 0;
	for (int z = 0; z < std::min(10, city->map->size.z); z++)
	{
		for (int y = bounds.p0.y; y < bounds.p1.y; y++)
		{
			for (int x = bounds.p0.x; x < bounds.p1.x; x++)
			{
				const auto tile = city->map->getTile(x, y, z);
				if (tile && tile->presentScenery &&
				    tile->presentScenery->type->tile_type == SceneryTileType::TileType::General)
				{
					structure += tile->presentScenery->type->value;
				}
			}
		}
	}
	return structure;
}

Vec2<int> Building::getOriginalCentre() const
{
	// bounds.p1 is exclusive
	return {bounds.p0.x + (bounds.p1.x - 1 - bounds.p0.x) / 2,
	        bounds.p0.y + (bounds.p1.y - 1 - bounds.p0.y) / 2};
}

bool Building::isAtLeastTenPercentIntact() const
{
	return currentStructure() * 10 >= originalStructure;
}

void Building::countDownDetectionTimeOut(unsigned int ticks)
{
	ticksDetectionTimeOut = ticksDetectionTimeOut > ticks ? ticksDetectionTimeOut - ticks : 0;
}

void Building::updateCargo(GameState &state)
{
	StateRef<Building> thisRef = {&state, getId(state, shared_from_this())};

	// Step 01: Consume cargo with destination = this or zero count or hostile destination
	for (auto it = cargo.begin(); it != cargo.end();)
	{
		if (it->count != 0 && it->destination == thisRef)
		{
			it->arrive(state);
		}
		if (it->count == 0)
		{
			it = cargo.erase(it);
		}
		else if (owner->isRelatedTo(it->destination->owner) == Organisation::Relation::Hostile)
		{
			it->seize(state, owner);
			it = cargo.erase(it);
		}
		else
		{
			it++;
		}
	}

	// Step 02: Check expiry dates and expire cargo
	for (auto &c : cargo)
	{
		if (c.checkExpiryDate(state, thisRef) && c.destination->owner == state.getPlayer())
		{
			fw().pushEvent(new GameBuildingEvent(GameEventType::CargoExpiresSoon, thisRef));
		}
	}

	// Step 03.01: If we spawn ferries just spawn them at this point
	if (!config().getBool("OpenApoc.NewFeature.CallExistingFerry"))
	{
		std::list<StateRef<Organisation>> ferryCompanies;
		for (auto &o : state.organisations)
		{
			if (!o.second->providesTransportationServices)
			{
				continue;
			}
			ferryCompanies.emplace_back(&state, o.first);
		}
		bool spawnedFerry = false;
		do
		{
			// See if cargo or passengers exist
			bool needCallFerry = false;
			spawnedFerry = false;
			if (!cargo.empty())
			{
				needCallFerry = true;
			}
			else
				for (auto &a : currentAgents)
				{
					if (a->missions.empty() ||
					    a->missions.front().type != AgentMission::MissionType::AwaitPickup)
					{
						continue;
					}
					needCallFerry = true;
					break;
				}
			if (!needCallFerry)
			{
				break;
			}
			// Passengers or cargo do exist, call one ferry
			// Cargo first
			for (auto &c : cargo)
			{
				// Find org that will ferry for us
				bool checkRelationship =
				    config().getBool("OpenApoc.NewFeature.FerryChecksRelationshipWhenBuying") ||
				    c.cost == 0;
				StateRef<Organisation> ferryCompany;
				for (auto &o : ferryCompanies)
				{
					if (checkRelationship)
					{
						if (o->isRelatedTo(c.destination->owner) == Organisation::Relation::Hostile)
						{
							continue;
						}
						if (c.originalOwner &&
						    o->isRelatedTo(c.originalOwner) == Organisation::Relation::Hostile)
						{
							continue;
						}
					}
					ferryCompany = o;
					break;
				}
				// Noone wants to ferry for us
				if (!ferryCompany)
				{
					continue;
				}
				// Find a vehicle type that will work for this type of cargo
				bool needBio = c.type == Cargo::Type::Bio;
				std::list<StateRef<VehicleType>> ferries;
				for (auto &t : state.vehicle_types)
				{
					if ((t.second->provideFreightBio && needBio) ||
					    (t.second->provideFreightCargo && !needBio))
					{
						ferries.emplace_back(&state, t.first);
					}
				}
				if (ferries.empty())
				{
					LogError("There is no ferry type for cargo with bio = {0} in the game!?",
					         needBio);
					return;
				}
				// Spawn a random vehicle type and provide service
				auto v = city->placeVehicle(state, pickRandom(state.rng, ferries), ferryCompany);
				v->enterBuilding(state, thisRef);
				v->provideService(state, true);
				spawnedFerry = true;
#ifdef DEBUG_VERBOSE_CARGO_SYSTEM
				LogWarning("Spawned cargo ferry {0} owned by {1} at {2}", v->type.id,
				           ferryCompany.id, thisRef.id);
#endif
				break;
			}
			// Ferry for agents
			for (auto &a : currentAgents)
			{
				if (a->missions.empty() ||
				    a->missions.front().type != AgentMission::MissionType::AwaitPickup)
				{
					continue;
				}
				// Find org that will ferry for us
				StateRef<Organisation> ferryCompany;
				for (auto &o : ferryCompanies)
				{
					if (o->isRelatedTo(a->owner) == Organisation::Relation::Hostile)
					{
						continue;
					}
					ferryCompany = o;
					break;
				}
				// Noone wants to ferry for us
				if (!ferryCompany)
				{
					continue;
				}
				// Find a vehicle type that will work for agents
				std::list<StateRef<VehicleType>> ferries;
				for (auto &t : state.vehicle_types)
				{
					if (t.second->provideFreightAgent)
					{
						ferries.emplace_back(&state, t.first);
					}
				}
				if (ferries.empty())
				{
					LogError("There is no ferry type for agents in the game!?");
					return;
				}
				// Spawn a random vehicle type and provide service
				auto v = city->placeVehicle(state, pickRandom(state.rng, ferries), ferryCompany);
				v->enterBuilding(state, thisRef);
				v->provideService(state, true);
				spawnedFerry = true;
#ifdef DEBUG_VERBOSE_CARGO_SYSTEM
				LogWarning("Spawned passenger ferry {0} owned by {1} at {2}", v->type.id,
				           ferryCompany.id, thisRef.id);
#endif
				break;
			}
			// Finally clear empty cargo
			for (auto it = cargo.begin(); it != cargo.end();)
			{
				if (it->count == 0)
				{
					it = cargo.erase(it);
				}
				else
				{
					it++;
				}
			}
		} while (spawnedFerry);
	}

	// Step 03.02: Compile list of carrying capacity required
	std::map<StateRef<Building>, std::map<StateRef<Organisation>, std::vector<int>>> spaceNeeded;
	std::set<StateRef<Building>> inboundFerries;
	std::set<StateRef<Building>> containsPurchase;
	for (auto &c : cargo)
	{
		if (c.count == 0)
		{
			// Cargo expired
			continue;
		}
		auto sourceOrg = (!c.originalOwner || c.destination->owner == c.originalOwner)
		                     ? nullptr
		                     : c.originalOwner;
		spaceNeeded[c.destination][sourceOrg].resize(3);
		if (c.type == Cargo::Type::Bio)
		{
#ifdef DEBUG_VERBOSE_CARGO_SYSTEM
			LogWarning("BIOCARGO: {0} needs to deliver {1} to {2}", thisRef.id,
			           c.count * c.space / c.divisor, c.destination.id);
#endif
			spaceNeeded[c.destination][sourceOrg][0] += std::max(1, c.count * c.space / c.divisor);
		}
		else
		{
#ifdef DEBUG_VERBOSE_CARGO_SYSTEM
			LogWarning("CARGO: {0} needs to deliver {1} to {2}", thisRef.id,
			           c.count * c.space / c.divisor, c.destination.id);
#endif
			spaceNeeded[c.destination][sourceOrg][1] += std::max(1, c.count * c.space / c.divisor);
		}
		if (c.cost > 0)
		{
			containsPurchase.insert(c.destination);
		}
	}
	for (auto &a : currentAgents)
	{
		if (a->missions.empty() ||
		    a->missions.front().type != AgentMission::MissionType::AwaitPickup)
		{
			continue;
		}
#ifdef DEBUG_VERBOSE_CARGO_SYSTEM
		LogWarning("AGENT: {0} needs to deliver to {1}", thisRef.id,
		           a->missions.front().targetBuilding.id);
#endif
		spaceNeeded[a->missions.front().targetBuilding][a->owner].resize(3);
		spaceNeeded[a->missions.front().targetBuilding][a->owner][2]++;
	}

	// Step 04: Find if carrying capacity is satisfied by incoming ferries
	if (!spaceNeeded.empty())
	{
		for (auto &v : state.vehicles)
		{
			// Check if in this city
			if (v.second->city != city)
			{
				continue;
			}
			// Check if is a ferry
			if (v.second->missions.empty() ||
			    v.second->missions.back().type != VehicleMission::MissionType::OfferService ||
			    v.second->missions.back().missionCounter > 0)
			{
				continue;
			}
			// Check which target building can reserve this transport
			for (auto &bld : spaceNeeded)
			{
				// Already satisfied
				if (bld.second.empty())
				{
					continue;
				}
				// Not bound for this building
				if (v.second->missions.back().targetBuilding != thisRef)
				{
					continue;
				}
				// Check if agrees to ferry for us:
				// - if this is not a purchase
				// - or if we're set to check purchases
				bool checkRelationship =
				    config().getBool("OpenApoc.NewFeature.FerryChecksRelationshipWhenBuying") ||
				    containsPurchase.find(bld.first) == containsPurchase.end();
				bool checkBuildingRelationship = false;
				for (auto &e : bld.second)
				{
					if (e.second[0] != 0 || e.second[1] != 0)
					{
						checkBuildingRelationship = true;
					}
				}
				if (checkRelationship && checkBuildingRelationship &&
				    v.second->owner->isRelatedTo(bld.first->owner) ==
				        Organisation::Relation::Hostile)
				{
					continue;
				}
				// Check for every cargo sending org
				bool reserved = false;
				for (auto &e : bld.second)
				{
					// Check it agrees to ferry for this org
					if (checkRelationship)
					{
						if (e.first && v.second->owner->isRelatedTo(e.first) ==
						                   Organisation::Relation::Hostile)
						{
							continue;
						}
					}
					// Check what exactly can it ferry
					if (v.second->type->provideFreightAgent && e.second[2] > 0)
					{
						reserved = true;
						int maxAmount = std::min(
						    v.second->getMaxPassengers() - v.second->getPassengers(), e.second[2]);
						e.second[2] -= maxAmount;
					}
					if (v.second->type->provideFreightCargo && e.second[1] > 0)
					{
						reserved = true;
						int maxAmount =
						    std::min(v.second->getMaxCargo() - v.second->getCargo(), e.second[1]);
						e.second[1] -= maxAmount;
					}
					if (v.second->type->provideFreightBio && e.second[0] > 0)
					{
						reserved = true;
						int maxAmount =
						    std::min(v.second->getMaxBio() - v.second->getBio(), e.second[0]);
						e.second[0] -= maxAmount;
					}
					if (reserved)
					{
						inboundFerries.insert(bld.first);
						break;
					}
				}
				// Clear up orgs that no longer need ferry
				if (reserved)
				{
					std::set<StateRef<Organisation>> orgsToRemove;
					for (auto &e : bld.second)
					{
						if (e.second[0] == 0 && e.second[1] == 0 && e.second[2] == 0)
						{
							orgsToRemove.insert(e.first);
						}
					}
					for (auto &o : orgsToRemove)
					{
						bld.second.erase(o);
					}
					break;
				}
			}
		}
		// Clear those satisfied
		std::set<StateRef<Building>> satisfiedBuildings;
		for (auto &bld : spaceNeeded)
		{
			// Already satisfied
			if (bld.second.empty())
			{
				satisfiedBuildings.insert(bld.first);
			}
		}
		for (auto &b : satisfiedBuildings)
		{
			spaceNeeded.erase(b);
		}
	}

	// Step 05: Order new ferries for remaining capacity
	if (!spaceNeeded.empty())
	{
		for (auto &v : state.vehicles)
		{
			// Check if in this city
			if (v.second->city != city)
			{
				continue;
			}
			// Check if company provides ferries and vehicle available
			if (!v.second->missions.empty() || !v.second->owner->providesTransportationServices)
			{
				continue;
			}
			// Check if is a ferry
			if (!v.second->type->provideFreightAgent && !v.second->type->provideFreightBio &&
			    !v.second->type->provideFreightCargo)
			{
				continue;
			}
			// Check which target building can reserve this transport
			for (auto &bld : spaceNeeded)
			{
				// Already satisfied
				if (bld.second.empty())
				{
					continue;
				}
				bool checkRelationship =
				    config().getBool("OpenApoc.NewFeature.FerryChecksRelationshipWhenBuying") ||
				    containsPurchase.find(bld.first) == containsPurchase.end();
				// Agrees to ferry for us
				bool checkBuildingRelationship = false;
				for (auto &e : bld.second)
				{
					if (e.second[0] != 0 || e.second[1] != 0)
					{
						checkBuildingRelationship = true;
					}
				}
				if (checkRelationship && checkBuildingRelationship &&
				    v.second->owner->isRelatedTo(bld.first->owner) ==
				        Organisation::Relation::Hostile)
				{
					continue;
				}
				bool reserved = false;
				for (auto &e : bld.second)
				{
					// Check it agrees to ferry for this org
					if (checkRelationship)
					{
						if (e.first && v.second->owner->isRelatedTo(e.first) ==
						                   Organisation::Relation::Hostile)
						{
							continue;
						}
					}
// Check what exactly can it ferry
#ifdef DEBUG_VERBOSE_CARGO_SYSTEM
					bool DEBUG_PASS = v.second->type->provideFreightAgent && e.second[2] > 0;
					bool DEBUG_CARGO = (v.second->type->provideFreightCargo && e.second[1] > 0) ||
					                   (v.second->type->provideFreightBio && e.second[0] > 0);
#endif
					if (v.second->type->provideFreightAgent && e.second[2] > 0)
					{
						reserved = true;
						int maxAmount = std::min(
						    v.second->getMaxPassengers() - v.second->getPassengers(), e.second[2]);
						e.second[2] -= maxAmount;
					}
					if (v.second->type->provideFreightCargo && e.second[1] > 0)
					{
						reserved = true;
						int maxAmount =
						    std::min(v.second->getMaxCargo() - v.second->getCargo(), e.second[1]);
						e.second[1] -= maxAmount;
					}
					if (v.second->type->provideFreightBio && e.second[0] > 0)
					{
						reserved = true;
						int maxAmount =
						    std::min(v.second->getMaxBio() - v.second->getBio(), e.second[0]);
						e.second[0] -= maxAmount;
					}
					// Order if we need it
					if (reserved)
					{
#ifdef DEBUG_VERBOSE_CARGO_SYSTEM
						LogWarning(
						    "Ordered ferry {0} name {1} in {2} type {3} owned by {4} bound for {5}",
						    DEBUG_CARGO && DEBUG_PASS ? "CA" : (DEBUG_CARGO ? "C" : "A"), v.first,
						    !v.second->currentBuilding ? "" : v.second->currentBuilding.id,
						    v.second->type.id, v.second->owner.id, bld.first.id);
#endif
						v.second->setMission(
						    state, VehicleMission::offerService(state, *v.second, thisRef));
						inboundFerries.insert(bld.first);
						break;
					}
				}
				// Clear up orgs that no longer need ferry
				if (reserved)
				{
					std::set<StateRef<Organisation>> orgsToRemove;
					for (auto &e : bld.second)
					{
						if (e.second[0] == 0 && e.second[1] == 0 && e.second[2] == 0)
						{
							orgsToRemove.insert(e.first);
						}
					}
					for (auto &o : orgsToRemove)
					{
						bld.second.erase(o);
					}
					break;
				}
			}
		}
		// Clear those satisfied
		std::set<StateRef<Building>> satisfiedBuildings;
		for (auto &e : spaceNeeded)
		{
			// Already satisfied
			if (e.second.empty())
			{
				satisfiedBuildings.insert(e.first);
			}
		}
		for (auto &b : satisfiedBuildings)
		{
			spaceNeeded.erase(b);
		}
	}

	// Step 06: Try to load cargo on owner's vehicles if:
	// - Allowed by game option
	// - Cargo is expiring
	// - Cargo had no ferries ordered for it
	if (config().getBool("OpenApoc.NewFeature.AllowManualCargoFerry"))
	{
		for (auto &c : cargo)
		{
			if (c.count == 0)
			{
				continue;
			}
			if (c.warned || inboundFerries.find(c.destination) == inboundFerries.end())
			{
				// First try those with matching home
				for (auto v : currentVehicles)
				{
					if (v->homeBuilding == c.destination)
					{
						v->provideService(state, false);
					}
				}
				// Then those with matching owner
				for (auto v : currentVehicles)
				{
					if (v->homeBuilding != c.destination && v->owner == c.destination->owner)
					{
						v->provideService(state, false);
					}
				}
			}
		}
	}

	// Step 07: Try to load agents on owner's vehicles if:
	// - Allowed by game option
	// - Agents are not to be serviced by incoming ferries
	if (config().getBool("OpenApoc.NewFeature.AllowManualCargoFerry"))
	{
		for (auto &bld : spaceNeeded)
		{
			for (auto &e : bld.second)
			{
				if (e.second[2] > 0)
				{
					// First try those with matching home
					for (auto v : currentVehicles)
					{
						if (v->homeBuilding == bld.first)
						{
							v->provideService(state, false);
						}
					}
					// Then those with matching owner
					for (auto v : currentVehicles)
					{
						if (v->homeBuilding != bld.first && v->owner == bld.first->owner)
						{
							v->provideService(state, false);
						}
					}
				}
			}
		}
	}

	// Step 08: Clear empty cargo
	for (auto it = cargo.begin(); it != cargo.end();)
	{
		if (it->count == 0)
		{
			it = cargo.erase(it);
		}
		else
		{
			it++;
		}
	}
}

int Building::getDetectionValue(GameState &state) const
{
	int value = 0;
	for (auto &c : current_crew)
	{
		value += c.second * c.first->detectionWeight;
	}
	// Day-one boost: before 16:00 on the first day
	if (state.gameTime.getDay() == 1 && state.gameTime.getHours() < 16)
	{
		value *= 100;
	}
	value = value * (function->detectionWeight - 2 * state.difficulty) / 100;
	// Halved once for an owner allied with the aliens, or else hostile to X-COM
	if (owner->getRelationTo(state.getAliens()) >= 75.0f)
	{
		value /= 2;
	}
	else if (owner->getRelationTo(state.getPlayer()) <= -50.0f)
	{
		value /= 2;
	}
	if (owner->takenOver)
	{
		value /= 2;
	}
	return value;
}

bool Building::detect(GameState &state)
{
	// The species reported: the k-th species present takes over the pick if random(100) < 100 / k
	StateRef<AgentType> reported;
	int present = 0;
	for (auto &id : AgentType::getAlienSpeciesOrder())
	{
		StateRef<AgentType> species{&state, id};
		auto it = current_crew.find(species);
		if (it == current_crew.end() || it->second <= 0)
		{
			continue;
		}
		present++;
		if (randBoundsInclusive(state.rng, 0, 100) < 100 / present)
		{
			reported = species;
		}
	}
	if (!reported)
	{
		return false;
	}
	if (randBoundsInclusive(state.rng, 0, 100) >= getDetectionValue(state) - 10)
	{
		return false;
	}
	ticksDetectionTimeOut = TICKS_DETECTION_TIMEOUT;
	detected = true;
	fw().pushEvent(new GameBuildingEvent(GameEventType::AlienSpotted,
	                                     {&state, Building::getId(state, shared_from_this())}));
	return true;
}

void Building::alienGrowth(GameState &state)
{
	// Species by species in the original's order, changing the counts in place, so aliens grown
	// earlier in the pass can grow again later in it (doc/first-infestation-spec.md section 5)
	for (auto &id : AgentType::getAlienSpeciesOrder())
	{
		StateRef<AgentType> species{&state, id};
		auto it = current_crew.find(species);
		if (it == current_crew.end() || it->second <= 0)
		{
			continue;
		}
		int growth = 0;
		for (int i = 0; i < it->second; i++)
		{
			if (randBoundsInclusive(state.rng, 0, 100) < species->growthChance)
			{
				growth++;
			}
		}
		if (growth == 0)
		{
			continue;
		}
		// Growing aliens are replaced by what they grow into, or simply leave
		it->second -= growth;
		const auto &options = species->growthOptions;
		if (!options.empty())
		{
			// One roll for the whole group; the last option takes whatever is left
			auto result = options.back().second;
			if (options.size() > 1)
			{
				const int roll = randBoundsInclusive(state.rng, 0, 100);
				for (auto &g : options)
				{
					if (roll < g.first)
					{
						result = g.second;
						break;
					}
				}
			}
			current_crew[result.first] += result.second * growth;
		}
		// Brainsuckers infiltrate the owner
		if (species->growthInfiltration > 0)
		{
			owner->infiltrationValue += growth * species->growthInfiltration *
			                            function->infiltrationSpeed * owner->infiltrationSpeed;
			if (owner->infiltrationValue > 200)
			{
				owner->infiltrationValue = 200;
			}
		}
	}
	// Each queenspawn lays an egg after the pass
	auto queens = current_crew.find({&state, "AGENTTYPE_QUEENSPAWN"});
	if (queens != current_crew.end() && queens->second > 0)
	{
		current_crew[{&state, "AGENTTYPE_MULTIWORM_EGG"}] += queens->second;
	}
	// Disable detection if no aliens are there
	detected = detected && hasAliens();
}

StateRef<Building> Building::pickAlienMovementTarget(GameState &state) const
{
	// The first 15 other buildings at least 10% intact whose centres are within 14 tiles on both
	// axes, one of them at random (doc/first-infestation-spec.md section 6)
	std::vector<StateRef<Building>> candidates;
	const auto centre = getOriginalCentre();
	for (auto &b : city->buildings)
	{
		if (b == this)
		{
			continue;
		}
		const auto other = b->getOriginalCentre();
		if (std::abs(other.x - centre.x) > ALIEN_MOVEMENT_RANGE ||
		    std::abs(other.y - centre.y) > ALIEN_MOVEMENT_RANGE)
		{
			continue;
		}
		if (!b->isAtLeastTenPercentIntact())
		{
			continue;
		}
		candidates.push_back(b);
		if (candidates.size() >= ALIEN_MOVEMENT_MAX_CANDIDATES)
		{
			break;
		}
	}
	if (candidates.empty())
	{
		return {};
	}
	return candidates[randBoundsInclusive(state.rng, 0, (int)candidates.size() - 1)];
}

void Building::moveAllAliensAway(GameState &state)
{
	if (!hasAliens())
	{
		return;
	}
	auto target = pickAlienMovementTarget(state);
	if (!target)
	{
		return;
	}
	for (auto &c : current_crew)
	{
		target->current_crew[c.first] += c.second;
	}
	current_crew.clear();
}

void Building::alienMovement(GameState &state)
{
	// doc/first-infestation-spec.md section 6
	if (!hasAliens())
	{
		return;
	}
	// One bonus roll shared by every species
	const int bonus = randBoundsInclusive(state.rng, 0, 30);
	std::map<StateRef<AgentType>, int> moving;
	int total = 0;
	for (auto &c : current_crew)
	{
		const int n = c.second * (c.first->movementPercent + bonus) / 100;
		if (n > 0)
		{
			moving[c.first] = n;
			total += n;
		}
	}
	if (total < 3)
	{
		return;
	}
	auto target = pickAlienMovementTarget(state);
	if (!target)
	{
		return;
	}
	// Easier to leave a building whose owner the aliens have taken over or are allied with
	int chance = 15 + 3 * total;
	if (owner->takenOver || owner->getRelationTo(state.getAliens()) >= 75.0f)
	{
		chance += 20;
	}
	if (randBoundsInclusive(state.rng, 0, 100) >= chance)
	{
		return;
	}
	// Into a base building too: that does not start a base defence
	for (auto &m : moving)
	{
		current_crew[m.first] -= m.second;
		target->current_crew[m.first] += m.second;
	}
}

void Building::underAttack(GameState &state, StateRef<Organisation> attacker)
{
	if (owner->isRelatedTo(attacker) == Organisation::Relation::Hostile)
	{
		std::list<StateRef<Vehicle>> toLaunch;
		for (auto &v : currentVehicles)
		{
			if (v->owner == owner && v->canDefend())
			{
				toLaunch.push_back(v);
			}
		}
		for (auto &v : toLaunch)
		{
			v->setMission(state, VehicleMission::patrol(state, *v, true, 5));
		}
		if (timeOfLastAttackEvent + TICKS_ATTACK_EVENT_TIMEOUT < state.gameTime.getTicks())
		{
			timeOfLastAttackEvent = state.gameTime.getTicks();
			fw().pushEvent(new GameBuildingEvent(GameEventType::BuildingAttacked,
			                                     {&state, shared_from_this()}, attacker));
		}
	}
}

void Building::collapse(GameState &state)
{
	std::list<sp<Scenery>> sceneryToCollapse;
	for (auto &p : buildingParts)
	{
		auto tile = city->map->getTile(p);
		if (tile->presentScenery)
		{
			sceneryToCollapse.push_back(tile->presentScenery);
		}
	}
	for (auto &s : sceneryToCollapse)
	{
		s->collapse(state);
	}
}

void Building::buildingPartChange(GameState &state, Vec3<int> part, bool intact)
{
	// FIXME: Implement proper base / building dying when enough is destroyed
	// Implement agents dying when building dies
	if (intact)
	{
		buildingParts.insert(part);
	}
	else
	{
		buildingParts.erase(part);
		if (buildingParts.find(crewQuarters) == buildingParts.end())
		{
			// Copy the list before iterating since die() modifies currentAgents
			auto agentsCopy = currentAgents;
			for (auto agent : agentsCopy)
			{
				agent->die(state, true);
			}
		}
		if (!isAlive())
		{
			if (base)
			{
				base->die(state, true);
			}
		}
	}
}

void Building::decreasePendingInvestigatorCount(GameState &state)
{
	--this->pendingInvestigatorCount;
	if (this->pendingInvestigatorCount == 0)
	{
		fw().pushEvent(new GameBuildingEvent(GameEventType::CommenceInvestigation,
		                                     {&state, shared_from_this()}));
	}
	else if (this->pendingInvestigatorCount < 0) // shouldn't happen
	{
		LogError("Building investigate count < 0?");
		this->pendingInvestigatorCount = 0;
	}
}

int Building::getAverageConstitution() const
{
	int totalConst = 0;
	unsigned relevantTiles = 0;
	for (const auto &p : buildingParts)
	{
		const auto tile = city->map->getTile(p);
		if (tile && tile->presentScenery && tile->presentScenery->type->isBuildingPart)
		{
			totalConst += tile->presentScenery->type->constitution;
			relevantTiles++;
		}
	}
	return (relevantTiles > 0) ? totalConst / relevantTiles : 0;
}

bool Building::occupied() const
{
	if (!this->currentAgents.empty())
	{
		return true;
	}
	if (!this->currentVehicles.empty())
	{
		for (auto &v : this->currentVehicles)
		{
			if (!v->currentAgents.empty())
			{
				return true;
			}
		}
	}
	return false;
}

bool Building::isAlive() const { return countActiveTiles() > 0; }

} // namespace OpenApoc
