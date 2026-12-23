#include "game/state/gamestate.h"
#include "framework/configfile.h"
#include "framework/data.h"
#include "framework/framework.h"
#include "framework/modinfo.h"
#include "framework/options.h"
#include "game/state/battle/battle.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/facility.h"
#include "game/state/city/scenery.h"
#include "game/state/city/startingbaselayout.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/city/vequipment.h"
#include "game/state/gameevent.h"
#include "game/state/gametime.h"
#include "game/state/message.h"
#include "game/state/rules/aequipmenttype.h"
#include "game/state/rules/battle/battlecommonsamplelist.h"
#include "game/state/rules/battle/battlemap.h"
#include "game/state/rules/battle/battlemapparttype.h"
#include "game/state/rules/battle/battleunitanimationpack.h"
#include "game/state/rules/battle/battleunitimagepack.h"
#include "game/state/rules/city/baselayout.h"
#include "game/state/rules/city/citycommonimagelist.h"
#include "game/state/rules/city/scenerytiletype.h"
#include "game/state/rules/city/ufogrowth.h"
#include "game/state/rules/city/ufoincursion.h"
#include "game/state/rules/city/ufomissionpreference.h"
#include "game/state/rules/city/ufopaedia.h"
#include "game/state/rules/city/vammotype.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/rules/doodadtype.h"
#include "game/state/shared/organisation.h"
#include "game/state/shared/projectile.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_vehicle.h"
#include "library/strings_format.h"
#include <algorithm>
#include <ctime>
#include <random>

namespace OpenApoc
{

GameState::GameState() : player(this) {}

GameState::~GameState()
{
	if (this->current_battle)
	{
		Battle::finishBattle(*this);
		Battle::exitBattle(*this);
	}
	for (auto &a : this->agents)
	{
		a.second->destroy();
	}
	for (auto &v : this->vehicles)
	{
		auto vehicle = v.second;
		vehicle->removeFromMap(*this);
		// Detach some back-pointers otherwise we get circular sp<> dependencies and leak
		// FIXME: This is not a 'good' way of doing this, maybe add a destroyVehicle() function? Or
		// make StateRefWeak<> or something?
		//
		vehicle->city.clear();
		vehicle->homeBuilding.clear();
		vehicle->currentBuilding.clear();
		vehicle->missions.clear();
		vehicle->equipment.clear();
		vehicle->mover = nullptr;
	}
	for (auto &b : this->player_bases)
	{
		for (auto &f : b.second->facilities)
		{
			if (f->lab)
			{
				f->lab->assigned_agents.clear();
				f->lab->current_project.clear();
				f->lab.clear();
			}
		}
		b.second->building.clear();
	}
	for (auto &org : this->organisations)
	{
		org.second->current_relations.clear();
	}
	for (auto &t : this->scenery_tile_types)
	{
		// Some damaged tile links can loop, causing a leak if they're not broken
		t.second->damagedTile.clear();
	}
	for (auto &building : this->buildings)
	{
		auto &bld = building.second;
		bld->city.clear();
		bld->function.clear();
		bld->owner.clear();
		bld->base_layout.clear();
		bld->base.clear();
		bld->battle_map.clear();
		bld->preset_crew.clear();
		bld->current_crew.clear();
		bld->currentVehicles.clear();
		bld->currentAgents.clear();
		bld->researchUnlock.clear();
		bld->accessTopic.clear();
	}
}

// Just a handy shortcut since it's shown on every single screen
UString GameState::getPlayerBalance() const { return formatCurrency(this->getPlayer()->balance); }

UString GameState::formatCurrency(int64_t amount) const
{
	auto formatted = Strings::fromInteger(amount);

	if (config().getBool("OpenApoc.NewFeature.formatAsCurrency"))
		formatted = Strings::formatTextAsCurrency(formatted);

	return formatted;
}

StateRef<Organisation> GameState::getOrganisation(const UString &orgID)
{
	return StateRef<Organisation>(this, orgID);
}

const StateRef<Organisation> &GameState::getPlayer() const { return this->player; }
StateRef<Organisation> GameState::getPlayer() { return this->player; }
const StateRef<Organisation> &GameState::getAliens() const { return this->aliens; }
StateRef<Organisation> GameState::getAliens() { return this->aliens; }
const StateRef<Organisation> &GameState::getGovernment() const { return this->government; }
StateRef<Organisation> GameState::getGovernment() { return this->government; }
const StateRef<Organisation> &GameState::getCivilian() const { return this->civilian; }
StateRef<Organisation> GameState::getCivilian() { return this->civilian; }

void GameState::initState()
{
	if (current_battle)
	{
		current_battle->initBattle(*this);
	}

	for (auto &c : this->cities)
	{
		auto &city = c.second;
		for (auto &s : city->scenery)
		{
			for (auto &b : city->buildings)
			{
				Vec2<int> pos2d{s->initialPosition.x, s->initialPosition.y};
				if (b->bounds.within(pos2d))
				{
					s->building = b;
					if (s->isAlive() && !s->type->commonProperty)
					{
						s->building->buildingParts.insert(s->initialPosition);
					}
					break;
				}
			}
		}
	}
	for (auto &c : this->cities)
	{
		auto &city = c.second;
		city->initCity(*this);
		if (newGame)
		{
			// if (c.first == "CITYMAP_HUMAN")
			{
				city->fillRoadSegmentMap(*this);
				city->initialSceneryLinkUp();

				// Use values provided with original maps for now
				// Uncomment this if algoritm improves
				// for (auto &b : c.second->buildings)
				//{
				//	b->initBuilding(*this);
				//}
			}
		}
		// Add vehicles to map
		for (auto &v : this->vehicles)
		{
			auto vehicle = v.second;
			if (vehicle->city == city && !vehicle->currentBuilding && !vehicle->betweenDimensions)
			{

				city->map->addObjectToMap(*this, vehicle);
			}
			vehicle->strategyImages = city_common_image_list->strategyImages;
			vehicle->setupMover();
		}
		for (auto &p : c.second->projectiles)
		{
			if (p->trackedVehicle)
				p->trackedObject = p->trackedVehicle->tileObject;
		}
		if (city->portals.empty())
		{
			city->generatePortals(*this);
		}
	}
	// Fill links for weapon's ammo
	for (auto &t : this->agent_equipment)
	{
		for (auto &w : t.second->weapon_types)
		{
			w->ammo_types.emplace(this, t.first);
		}

		// Fixing brainsucker pod store space for older saves
		if (t.first == "AEQUIPMENTTYPE_BRAINSUCKER_POD")
		{
			t.second->store_space = 1;
		}
	}

	for (auto &a : this->agent_types)
	{
		a.second->gravLiftSfx = battle_common_sample_list->gravlift;
	}
	for (auto &a : this->agents)
	{
		a.second->leftHandItem = a.second->getFirstItemInSlot(EquipmentSlotType::LeftHand, false);
		a.second->rightHandItem = a.second->getFirstItemInSlot(EquipmentSlotType::RightHand, false);
	}

	// In case this is an older savegame, check that all critical data is there
	if (this->agent_salary.empty())
	{
		this->agent_salary = {{AgentType::Role::Soldier, 600},
		                      {AgentType::Role::BioChemist, 800},
		                      {AgentType::Role::Physicist, 800},
		                      {AgentType::Role::Engineer, 800}};
	}
	if (this->agent_fired_penalty.empty())
	{
		this->agent_fired_penalty = {{AgentType::Role::Soldier, 0},
		                             {AgentType::Role::BioChemist, 0},
		                             {AgentType::Role::Physicist, 0},
		                             {AgentType::Role::Engineer, 0}};
	}
	if (this->weekly_rating_rules.empty())
	{
		this->weekly_rating_rules = {{-1600, -4}, {-800, -5}, {-400, -10}, {0, -15},  {12800, 4},
		                             {6400, 5},   {3200, 8},  {1600, 12},  {800, 16}, {400, 20}};
	}

	if (newGame)
	{
		// Initialize organization funding by running throught two-week funding
		// This lets workers to move around
		updateOrgFinances();
		updateOrgFinances();
	}

	// Run necessary methods for different types
	research.updateTopicList();
	// Apply mods (Stub until we actually have mods)
	applyMods();
	// Validate
	validate();

	skipTurboCalculations = config().getBool("OpenApoc.NewFeature.SkipTurboMovement");
}

void GameState::applyMods() {}

void GameState::setCurrentCity(StateRef<City> city)
{
	current_city = city;
	for (auto &u : current_city->researchUnlock)
	{
		u->forceComplete();
	}
}

void GameState::validate()
{
	LogWarning("Validating GameState");
	validateResearch();
	validateScenery();
	LogWarning("Validated GameState");
}

void GameState::validateResearch()
{
	for (auto &t : research.topics)
	{
		if (t.second->type == ResearchTopic::Type::Engineering)
		{
			if (t.second->itemId.length() == 0)
			{
				LogError("EMPTY REFERENCE resulting item for {0}", t.first);
			}
			else
			{
				bool fail = false;
				switch (t.second->item_type)
				{
					case ResearchTopic::ItemType::VehicleEquipment:
						if (vehicle_equipment.find(t.second->itemId) == vehicle_equipment.end())
						{
							fail = true;
						}
						break;
					case ResearchTopic::ItemType::VehicleEquipmentAmmo:
						if (vehicle_ammo.find(t.second->itemId) == vehicle_ammo.end())
						{
							fail = true;
						}
						break;
					case ResearchTopic::ItemType::AgentEquipment:
						if (agent_equipment.find(t.second->itemId) == agent_equipment.end())
						{
							fail = true;
						}
						break;
					case ResearchTopic::ItemType::Craft:
						if (vehicle_types.find(t.second->itemId) == vehicle_types.end())
						{
							fail = true;
						}
						break;
				}
				if (fail)
				{
					LogError("{0} DOES NOT EXIST: referenced as manufactured by {1}",
					         t.second->itemId, t.first);
				}
			}
		}
		for (auto &rd : t.second->dependencies.research)
		{
			for (auto &topic : rd.topics)
			{
				if (topic.id.length() == 0)
				{
					LogError("EMPTY REFERENCE required topic for {0}", t.first);
				}
				else if (research.topics.find(topic.id) == research.topics.end())
				{
					LogError("{0} DOES NOT EXIST: referenced as required topic for {1}", topic.id,
					         t.first);
				}
			}
		}
		for (auto &entry : t.second->dependencies.items.agentItemsRequired)
		{
			if (entry.first.id.length() == 0)
			{
				LogError("EMPTY REFERENCE required item for {0}", t.first);
			}
			else if (agent_equipment.find(entry.first.id) == agent_equipment.end())
			{
				LogError("{0} DOES NOT EXIST: referenced as required item for {1}", entry.first.id,
				         t.first);
			}
		}
		for (auto &entry : t.second->dependencies.items.agentItemsConsumed)
		{
			if (entry.first.id.length() == 0)
			{
				LogError("EMPTY REFERENCE consumed item for {0}", t.first);
			}
			else if (agent_equipment.find(entry.first.id) == agent_equipment.end())
			{
				LogError("{0} DOES NOT EXIST: referenced as consumed item for {1}", entry.first.id,
				         t.first);
			}
		}
		for (auto &entry : t.second->dependencies.items.vehicleItemsRequired)
		{
			if (entry.first.id.length() == 0)
			{
				LogError("EMPTY REFERENCE required item for {0}", t.first);
			}
			else if (vehicle_equipment.find(entry.first.id) == vehicle_equipment.end())
			{
				LogError("{0} DOES NOT EXIST: referenced as required item for {1}", entry.first.id,
				         t.first);
			}
		}
		for (auto &entry : t.second->dependencies.items.vehicleItemsConsumed)
		{
			if (entry.first.id.length() == 0)
			{
				LogError("EMPTY REFERENCE consumed item for {0}", t.first);
			}
			else if (vehicle_equipment.find(entry.first.id) == vehicle_equipment.end())
			{
				LogError("{0} DOES NOT EXIST: referenced as consumed item for {1}", entry.first.id,
				         t.first);
			}
		}
		for (auto &entry : t.second->dependencies.items.agentItemsConsumed)
		{
			if (t.second->dependencies.items.agentItemsRequired.find(entry.first) ==
			    t.second->dependencies.items.agentItemsRequired.end())
			{
				LogError("Consumed agent item {0} not in required list for topic {1}",
				         entry.first.id, t.first);
			}
			else if (t.second->dependencies.items.agentItemsRequired.at(entry.first) < entry.second)
			{
				LogError("Consumed agent items {0} has bigger count than required for topic {1}",
				         entry.first.id, t.first);
			}
		}
		for (auto &entry : t.second->dependencies.items.vehicleItemsConsumed)
		{
			if (t.second->dependencies.items.vehicleItemsRequired.find(entry.first) ==
			    t.second->dependencies.items.vehicleItemsRequired.end())
			{
				LogError("Consumed vehicle item {0} not in required list for topic {1}",
				         entry.first.id, t.first);
			}
			else if (t.second->dependencies.items.vehicleItemsRequired.at(entry.first) <
			         entry.second)
			{
				LogError("Consumed vehicle item {0} has bigger count than required for topic {1}",
				         entry.first.id, t.first);
			}
		}
	}
}

void GameState::validateScenery()
{
	for (auto &sc : scenery_tile_types)
	{
		auto thisSc = StateRef<SceneryTileType>{this, sc.first};
		std::set<StateRef<SceneryTileType>> seenTypes;
		while (thisSc->damagedTile)
		{
			seenTypes.insert(thisSc);
			bool roadAlive = false;
			bool roadDead = false;
			bool newRoad = false;
			if (thisSc->tile_type != SceneryTileType::TileType::Road &&
			    thisSc->damagedTile->tile_type == SceneryTileType::TileType::Road)
			{
				newRoad = true;
			}
			else
			{
				for (int i = 0; i < 4; i++)
				{
					if (thisSc->connection[i] &&
					    thisSc->connection[i] == thisSc->damagedTile->connection[i])
					{
						roadAlive = true;
					}
					if (thisSc->connection[i] &&
					    thisSc->connection[i] != thisSc->damagedTile->connection[i])
					{
						roadDead = true;
					}
					if (!thisSc->connection[i] &&
					    thisSc->connection[i] != thisSc->damagedTile->connection[i])
					{
						newRoad = true;
					}
				}
			}
			if (newRoad || (roadAlive && roadDead))
			{
				LogError("ROAD MUTATION: In {0} when damaged from {1} to {2} roads go "
				         "[{3}{4}{5}{6}] "
				         "to [{7}{8}{9}{10}]",
				         sc.first, thisSc.id, thisSc->damagedTile.id, (int)thisSc->connection[0],
				         (int)thisSc->connection[1], (int)thisSc->connection[2],
				         (int)thisSc->connection[3], (int)thisSc->damagedTile->connection[0],
				         (int)thisSc->damagedTile->connection[1],
				         (int)thisSc->damagedTile->connection[2],
				         (int)thisSc->damagedTile->connection[3]);
			}
			if (seenTypes.find(thisSc->damagedTile) != seenTypes.end())
			{
				break;
			}
			thisSc = thisSc->damagedTile;
		}
	}
}

void GameState::validateAgentEquipment()
{
	for (auto &ae : agent_equipment)
	{
		if (ae.second->type == AEquipmentType::Type::Ammo)
		{
			if (ae.second->max_ammo == 0)
			{
				LogError(
				    "{0} ZERO MAX AMMO: equipment of type ammo must always have non-zero max ammo",
				    ae.first);
			}
			if (ae.second->max_ammo != 1 && ae.second->bioStorage)
			{
				LogError("{0} BIO AMMO CLIP: equipment stored in alien containment must never have "
				         "max ammo other than 1",
				         ae.first);
			}
		}
	}
}

void GameState::fillOrgStartingProperty()
{
	for (auto &o : this->organisations)
	{
		o.second->updateVehicleAgentPark(*this);
		for (auto &m : o.second->recurring_missions[{this, "CITYMAP_HUMAN"}])
		{
			m.time +=
			    gameTime.getTicks() +
			    randBoundsInclusive(rng, (uint64_t)0,
			                        m.pattern.maxIntervalRepeat - m.pattern.minIntervalRepeat) -
			    m.pattern.minIntervalRepeat / 2;
		}
	}
	updateApplicants();
}

void GameState::startGame()
{
	if (config().getBool("OpenApoc.NewFeature.SeedRng"))
	{
		const auto seed = static_cast<uint64_t>(std::time(nullptr));
		LogInfo("Seeding game RNG with {0}", seed);
		rng.seed(seed);
	}

	agentEquipmentTemplates.resize(10);

	// Setup orgs
	for (auto &pair : this->organisations)
	{
		pair.second->ticksTakeOverAttemptAccumulated =
		    randBoundsExclusive(rng, (unsigned)0, TICKS_PER_TAKEOVER_ATTEMPT);
		// Initial relationship randomiser
		// Not for player or civilians
		if (pair.first == player.id || pair.first == civilian.id)
		{
			continue;
		}
		for (auto &entry : pair.second->current_relations)
		{
			// Not for civilians or perfect relationships
			if (entry.second == 100.0f || entry.first == civilian)
			{
				continue;
			}
			// The original (doc/relations-bribes-spec.md 4): first a random +- 10, then the
			// difficulty's sway on the result
			entry.second += randBoundsInclusive(rng, -10, 10);
			if (difficulty > 0)
			{
				// Relationship vs player is adjusted by flat 5/0/-5/-10
				if (entry.first == player)
				{
					entry.second += 10 - 5 * difficulty;
				}
				// Positive relationship is improved randomly
				else if (entry.second > 0.0f)
				{
					entry.second += randBoundsInclusive(rng, 0, 3 * difficulty);
				}
				// Negative or zero relationship with non-aliens is worsened randomly
				else if (entry.first != aliens)
				{
					entry.second -= randBoundsInclusive(rng, 0, 5 * difficulty);
				}
			}

			// Finally stay in bounds
			entry.second = clamp(entry.second, -100.0f, 100.0f);
			// Sync up long-term value for initial relationships
			pair.second->long_term_relations[entry.first] = entry.second;

			// Set player reverse relationships
			if (entry.first == getPlayer())
			{
				getPlayer()->current_relations[{this, pair.first}] = entry.second;
			}
		}
	}

	// Setup buildings
	for (auto &pair : this->cities)
	{
		for (auto &b : pair.second->buildings)
		{
			b->ticksDetectionAttemptAccumulated =
			    randBoundsExclusive(rng, (unsigned)0, TICKS_PER_DETECTION_ATTEMPT[difficulty]);
		}
	}
	// Setup scenery
	for (auto &pair : this->cities)
	{
		auto &city = pair.second;
		// Start the game with all buildings whole
		for (auto &tilePair : city->initial_tiles)
		{
			auto s = mksp<Scenery>();

			s->type = tilePair.second;
			s->initialPosition = tilePair.first;
			s->currentPosition = s->initialPosition;

			city->scenery.push_back(s);
		}
	}

	// Add aliens into random building
	int counter = 0;
	int giveUpCount = 100;
	auto buildingIt = this->cities["CITYMAP_HUMAN"]->buildings.begin();
	do
	{
		int buildID =
		    randBoundsExclusive(rng, 0, (int)this->cities["CITYMAP_HUMAN"]->buildings.size());
		buildingIt = this->cities["CITYMAP_HUMAN"]->buildings.begin();
		for (int i = 0; i < buildID; i++)
		{
			buildingIt++;
		}
		counter++;
	} while ((*buildingIt)->owner->current_relations[player] < 0 || counter >= giveUpCount);

	for (auto &l : initial_aliens.at(difficulty))
	{
		(*buildingIt)->current_crew[l.first] = randBoundsExclusive(rng, l.second.x, l.second.y);
	}
	(*buildingIt)->initialInfiltration = true;

	gameTime = GameTime::midday();

	updateEndOfWeek(true);

	newGame = true;
	firstDetection = true;
	nextInvasion = gameTime.getTicks() + 10 * TICKS_PER_HOUR +
	               randBoundsInclusive(rng, 0, (int)(2 * TICKS_PER_HOUR));
}

// Both start modes exclude the building seeded with aliens during startup.
std::vector<StateRef<Building>> GameState::getStartingBaseBuildings() const
{
	std::vector<StateRef<Building>> buildingsWithBases;
	auto humanCity = cities.find("CITYMAP_HUMAN");
	if (humanCity == cities.end() || !humanCity->second)
	{
		return buildingsWithBases;
	}
	for (const auto &b : humanCity->second->buildings)
	{
		if (b && b->base_layout && !b->initialInfiltration)
		{
			buildingsWithBases.push_back(b);
		}
	}
	return buildingsWithBases;
}

StateRef<Building> GameState::pickStartingBaseBuilding()
{
	const auto buildings = getStartingBaseBuildings();
	if (buildings.empty())
	{
		LogError("City map has no buildings with valid base layouts");
		return {};
	}
	std::uniform_int_distribution<int> pick(0, buildings.size() - 1);
	return buildings[pick(rng)];
}

bool GameState::fillPlayerStartingProperty()
{
	const auto humanCity = cities.find("CITYMAP_HUMAN");
	if (humanCity == cities.end() || !humanCity->second)
	{
		LogError("Missing human city map for campaign start");
		return false;
	}
	setCurrentCity({this, humanCity->second});

	const auto building = pickStartingBaseBuilding();
	if (!building)
	{
		return false;
	}
	auto base = mksp<Base>(*this, building);
	base->startingBase(*this);
	grantPlayerStartingProperty(base);
	return true;
}

bool GameState::fillPlayerStartingProperty(const UString &buildingId, const StartingBasePlan *plan)
{
	const auto candidates = getStartingBaseBuildings();
	const auto chosen =
	    std::find_if(candidates.begin(), candidates.end(),
	                 [&](const auto &candidate) { return candidate.id == buildingId; });
	if (chosen == candidates.end())
	{
		LogError("Invalid starting base building ID {0}", buildingId);
		return false;
	}

	// Validate against the live rules before creating the base or any labs.
	StartingBaseLayout layout(*this, *(*chosen)->base_layout);
	if (!layout.isValid())
	{
		return false;
	}
	if (plan)
	{
		for (const auto &[id, pos] : *plan)
		{
			if (!layout.place(id, pos))
			{
				LogWarning("Invalid starting facility placement: {0} at {1}", id, pos);
				return false;
			}
		}
		if (!layout.complete())
		{
			return false;
		}
	}

	setCurrentCity({this, "CITYMAP_HUMAN"});
	auto base = mksp<Base>(*this, *chosen);
	if (plan)
	{
		auto orderedPlan = *plan;
		std::stable_sort(orderedPlan.begin(), orderedPlan.end(),
		                 [](const auto &a, const auto &b) { return a.first < b.first; });
		for (const auto &[id, pos] : orderedPlan)
		{
			base->buildFacility(*this, {this, id}, pos, true);
		}
	}
	else
	{
		base->startingBase(*this);
	}
	grantPlayerStartingProperty(base);
	return true;
}

void GameState::grantPlayerStartingProperty(const sp<Base> &base)
{
	const auto bld = base->building.getSp();
	base->name = "Base " + Strings::fromInteger(this->player_bases.size() + 1);
	this->player_bases[Base::getPrefix() + Strings::fromInteger(this->player_bases.size() + 1)] =
	    base;
	bld->owner = this->getPlayer();
	bld->base = {this, base};
	this->current_base = {this, base};

	// Give the player one of each equipable vehicle
	/*for (auto &it : this->vehicle_types)
	{
	    auto &type = it.second;
	    if (!type->equipment_screen)
	        continue;
	    auto v = current_city->placeVehicle(*this, {this, type}, this->getPlayer(), {this, bld});
	    v->homeBuilding = v->currentBuilding;
	}*/
	for (auto &pair : this->initial_vehicles)
	{
		auto v = current_city->createVehicle(*this, pair.first, this->getPlayer(), {this, bld});
		v->homeBuilding = v->currentBuilding;
		for (auto &eq : pair.second)
		{
			auto device = v->addEquipment(*this, eq);
			device->ammo = eq->max_ammo;
		}
	}
	// Give the player initial vehicle equipment
	for (auto &pair : this->initial_vehicle_equipment)
	{
		base->inventoryVehicleEquipment[pair.first.id] = pair.second;
	}
	// Give the player initial vehicle ammo
	for (auto &pair : this->initial_vehicle_ammo)
	{
		base->inventoryVehicleAmmo[pair.first.id] = pair.second;
	}
	// Give base starting agent equipment
	for (auto &pair : this->initial_base_agent_equipment)
	{
		auto &equipmentID = pair.first;
		base->inventoryAgentEquipment[equipmentID] = pair.second;
	}
	// Give starting agents and their equipment
	for (auto &agentTypePair : this->initial_agents)
	{
		auto type = agentTypePair.first;
		auto count = agentTypePair.second;
		auto it = initial_agent_equipment.begin();
		while (count > 0)
		{
			auto agent = this->agent_generator.createInitAgent(*this, this->getPlayer(), type);
			if (agent->type->canTrain)
			{
				agent->trainingAssignment = agent->initial_stats.psi_energy > 30
				                                ? TrainingAssignment::Psi
				                                : TrainingAssignment::Physical;
			}
			agent->homeBuilding = base->building;
			agent->city = agent->homeBuilding->city;
			agent->enterBuilding(*this, agent->homeBuilding);
			count--;
			if (type == AgentType::Role::Soldier && it != initial_agent_equipment.end())
			{
				for (auto &t : *it)
				{
					if (t->type == AEquipmentType::Type::Armor)
					{
						EquipmentSlotType slotType = EquipmentSlotType::General;
						switch (t->body_part)
						{
							case BodyPart::Body:
								slotType = EquipmentSlotType::ArmorBody;
								break;
							case BodyPart::Legs:
								slotType = EquipmentSlotType::ArmorLegs;
								break;
							case BodyPart::Helmet:
								slotType = EquipmentSlotType::ArmorHelmet;
								break;
							case BodyPart::LeftArm:
								slotType = EquipmentSlotType::ArmorLeftHand;
								break;
							case BodyPart::RightArm:
								slotType = EquipmentSlotType::ArmorRightHand;
								break;
						}
						agent->addEquipmentByType(*this, {this, t->id}, slotType, false);
					}
					else if (t->type == AEquipmentType::Type::Ammo ||
					         t->type == AEquipmentType::Type::MediKit ||
					         t->type == AEquipmentType::Type::Grenade)
					{
						agent->addEquipmentByType(*this, {this, t->id}, EquipmentSlotType::General,
						                          false);
					}
					else
					{
						agent->addEquipmentByType(*this, {this, t->id}, false);
					}
				}
				it++;
			}
		}
	}

	// Start player centered on base
	auto bldBounds = bld->bounds;

	Vec2<int> buildingCenter = (bldBounds.p0 + bldBounds.p1) / 2;
	bld->city->cityViewScreenCenter = {buildingCenter.x, buildingCenter.y, 1.0f};
}

void GameState::invasion()
{
	auto invadedCity = StateRef<City>{this, "CITYMAP_HUMAN"};
	if (current_city != invadedCity)
	{
		nextInvasion += TICKS_PER_MINUTE;
		return;
	}
	nextInvasion = gameTime.getTicks() + 24 * TICKS_PER_HOUR +
	               randBoundsInclusive(rng, 0, (int)(72 * TICKS_PER_HOUR));

	auto invadingCity = StateRef<City>{this, "CITYMAP_ALIEN"};
	auto invadingOrg = StateRef<Organisation>{this, "ORG_ALIEN"};

	// Set a list of possible participants
	std::map<UString, int> vehicleLimits;
	std::map<UString, std::list<sp<Vehicle>>> invaders;
	for (auto &v : vehicles)
	{
		if (v.second->owner == invadingOrg && v.second->city == invadingCity)
		{
			vehicleLimits[v.second->type.id]++;
			invaders[v.second->type.id].push_back(v.second);
		}
	}
	// Select a random mission type
	int week = this->gameTime.getWeek();
	auto preference = this->ufo_mission_preference.find(
	    format("{0}{1}", UFOMissionPreference::getPrefix(), week));
	if (preference == this->ufo_mission_preference.end())
	{
		preference = this->ufo_mission_preference.find(
		    format("{0}{1}", UFOMissionPreference::getPrefix(), "DEFAULT"));
	}
	auto missionType = pickRandom(rng, preference->second->missionList);
	// Compile list of missions rated by priority
	std::map<int, sp<UFOIncursion>> incursions;
	for (auto &e : ufo_incursions)
	{
		if (e.second->primaryMission == missionType)
		{
			incursions[e.second->priority] = e.second;
		}
	}
	// Find first incursion by type that fits
	sp<UFOIncursion> currentIncursion;
	for (auto &inc : incursions)
	{
		auto limits = vehicleLimits;
		for (auto &v : inc.second->primaryList)
		{
			limits[v.first] -= v.second;
		}
		for (auto &v : inc.second->attackList)
		{
			limits[v.first] -= v.second;
		}
		for (auto &v : inc.second->escortList)
		{
			limits[v.first] -= v.second;
		}
		bool enoughVehicles = true;
		for (auto &v : limits)
		{
			if (v.second < 0)
			{
				enoughVehicles = false;
				break;
			}
		}
		if (enoughVehicles)
		{
			currentIncursion = inc.second;
			break;
		}
	}
	if (!currentIncursion)
	{
		return;
	}

	std::set<StateRef<Vehicle>> escorted;
	for (auto &v : currentIncursion->primaryList)
	{
		for (int i = 0; i < v.second; i++)
		{
			auto invader = invaders[v.first].front();
			invaders[v.first].pop_front();

			invader->enterDimensionGate(*this);
			invader->equipDefaultEquipment(*this);
			invader->city = invadedCity;
			invader->setMission(*this, VehicleMission::arriveFromDimensionGate(*this, *invader));
			switch (missionType)
			{
				case UFOIncursion::PrimaryMission::Attack:
					invader->addMission(*this, VehicleMission::attackBuilding(*this, *invader),
					                    true);
					break;
				case UFOIncursion::PrimaryMission::Infiltration:
					invader->addMission(
					    *this, VehicleMission::infiltrateOrSubvertBuilding(*this, *invader, false),
					    true);
					break;
				case UFOIncursion::PrimaryMission::Subversion:
					invader->addMission(
					    *this, VehicleMission::infiltrateOrSubvertBuilding(*this, *invader, true),
					    true);
					break;
				case UFOIncursion::PrimaryMission::Overspawn:
					LogWarning("Implement Overspawn, just attacking for now");
					// FIXME: Implement Overspawn, just attacking for now
					invader->addMission(*this, VehicleMission::attackBuilding(*this, *invader),
					                    true);
					break;
			}
			escorted.emplace(this, invader);
		}
	}
	for (auto &v : currentIncursion->escortList)
	{
		for (int i = 0; i < v.second; i++)
		{
			auto invader = invaders[v.first].front();
			invaders[v.first].pop_front();

			invader->enterDimensionGate(*this);
			invader->city = invadedCity;
			invader->setMission(*this, VehicleMission::arriveFromDimensionGate(*this, *invader));
			// This creates a copy of escorted list in randomised order
			auto escortedCopy = escorted;
			std::list<StateRef<Vehicle>> escortedRandomized;
			while (!escortedCopy.empty())
			{
				auto item = pickRandom(rng, escortedCopy);
				escortedCopy.erase(item);
				escortedRandomized.push_back(item);
			}
			invader->addMission(
			    *this, VehicleMission::followVehicle(*this, *invader, escortedRandomized), true);
		}
	}
	for (auto &v : currentIncursion->attackList)
	{
		for (int i = 0; i < v.second; i++)
		{
			auto invader = invaders[v.first].front();
			invaders[v.first].pop_front();

			invader->enterDimensionGate(*this);
			invader->city = invadedCity;
			invader->setMission(*this, VehicleMission::arriveFromDimensionGate(*this, *invader));
			invader->addMission(*this, VehicleMission::attackBuilding(*this, *invader), true);
		}
	}
}

bool GameState::canTurbo() const
{
	if (!this->current_city->projectiles.empty())
	{
		return false;
	}
	for (auto &v : this->vehicles)
	{
		if (!v.second->isDead() && v.second->city == this->current_city &&
		    v.second->tileObject != nullptr)
		{
			if (v.second->type->aggressiveness > 0 &&
			    v.second->owner->isRelatedTo(this->getPlayer()) ==
			        Organisation::Relation::Hostile &&
			    !v.second->crashed)
			{
				return false;
			}
			for (auto &m : v.second->missions)
			{
				if (m.type == VehicleMission::MissionType::AttackBuilding ||
				    m.type == VehicleMission::MissionType::AttackVehicle)
				{
					return false;
				}
			}
		}
	}
	return true;
}

/**
 * Immediately remove all dead objects.
 */
void OpenApoc::GameState::cleanUpDeathNote()
{
	// Any additional death notes should processed here.
	if (!vehiclesDeathNote.empty())
	{
		for (auto &name : this->vehiclesDeathNote)
		{
			vehicles.erase(name);

			// Remove vehicle from selection
			for (const auto &[cityId, city] : cities)
			{
				for (auto it = city->cityViewSelectedOwnedVehicles.begin();
				     it != city->cityViewSelectedOwnedVehicles.end();)
				{
					if (it->id == name)
					{
						it = city->cityViewSelectedOwnedVehicles.erase(it);
					}
					else
					{
						++it;
					}
				}
				for (auto it = city->cityViewSelectedOtherVehicles.begin();
				     it != city->cityViewSelectedOtherVehicles.end();)
				{
					if (it->id == name)
					{
						it = city->cityViewSelectedOtherVehicles.erase(it);
					}
					else
					{
						++it;
					}
				}
			}
		}
		vehiclesDeathNote.clear();
	}

	if (!agentsDeathNote.empty())
	{
		for (auto &name : this->agentsDeathNote)
		{
			agents.erase(name);

			// Remove from selection
			for (const auto &[cityId, city] : cities)
			{
				for (auto it = city->cityViewSelectedBios.begin();
				     it != city->cityViewSelectedBios.end();)
				{
					if (it->id == name)
					{
						it = city->cityViewSelectedBios.erase(it);
					}
					else
					{
						++it;
					}
				}
				for (auto it = city->cityViewSelectedPhysics.begin();
				     it != city->cityViewSelectedPhysics.end();)
				{
					if (it->id == name)
					{
						it = city->cityViewSelectedPhysics.erase(it);
					}
					else
					{
						++it;
					}
				}
				for (auto it = city->cityViewSelectedEngineers.begin();
				     it != city->cityViewSelectedEngineers.end();)
				{
					if (it->id == name)
					{
						it = city->cityViewSelectedEngineers.erase(it);
					}
					else
					{
						++it;
					}
				}
			}
		}
		agentsDeathNote.clear();
	}
}

void GameState::update(unsigned int ticks)
{
	if (this->current_battle)
	{
		this->current_battle->update(*this, ticks);
		gameTime.addTicks(ticks);
	}
	else
	{
		// Roll back to time before battle and stuff
		if (gameTimeBeforeBattle.getTicks() != 0)
		{
			updateAfterBattle();
		}

		current_city->update(*this, ticks);

		for (auto &o : this->organisations)
		{
			o.second->updateMissions(*this);
		}

		for (auto &v : this->vehicles)
		{
			if (v.second->city == current_city)
			{
				auto vehicleMission = v.second->missions;
				if (!vehicleMission.empty() &&
				    vehicleMission.back().type == VehicleMission::MissionType::AttackVehicle &&
				    (vehicleMission.back().targetVehicle == nullptr ||
				     vehicleMission.back().targetVehicle->city != current_city))
				{
					v.second->clearMissions(*this);
					v.second->addMission(*this, VehicleMission::gotoBuilding(
					                                *this, *v.second, v.second->homeBuilding));
				}
				v.second->update(*this, ticks);
			}
		}

		for (auto &a : this->agents)
		{
			if (a.second->city == current_city)
			{
				a.second->update(*this, ticks);
			}
		}

		cleanUpDeathNote();

		gameTime.addTicks(ticks);

		if (gameTime.getTicks() > nextInvasion)
		{
			invasion();
		}
		if (gameTime.secondPassed())
		{
			this->updateEndOfSecond();
		}
		if (gameTime.fiveMinutesPassed())
		{
			this->updateEndOfFiveMinutes();
		}
		if (gameTime.hourPassed())
		{
			this->updateEndOfHour();
		}
		if (gameTime.dayPassed())
		{
			this->updateEndOfDay();
		}
		if (gameTime.weekPassed())
		{
			this->updateEndOfWeek(false);
		}
		gameTime.clearFlags();

		// Call again in case any of periodic updates added items to death note list
		// TBD: unify mark-and-sweep StateObject into singe system
		cleanUpDeathNote();
	}
}

void GameState::updateEndOfSecond()
{
	for (auto &b : current_city->buildings)
	{
		b->updateCargo(*this);
	}
	for (auto &v : vehicles)
	{
		if (v.second->city == current_city)
		{
			v.second->updateEachSecond(*this);
		}
	}
	for (auto &a : this->agents)
	{
		if (a.second->city == current_city)
		{
			a.second->updateEachSecond(*this);
		}
	}
}

void GameState::updateEndOfFiveMinutes()
{
	// TakeOver calculation stops when org is taken over
	for (auto &o : this->organisations)
	{
		if (o.second->takenOver)
		{
			continue;
		}
		o.second->updateTakeOver(*this, TICKS_PER_MINUTE * 5);
		if (o.second->takenOver)
		{
			break;
		}
	}

	for (auto &b : current_city->buildings)
	{
		if (!b->base || b->owner != getPlayer())
		{
			continue;
		}

		auto base = b->base;
		for (auto it = b->currentVehicles.begin(); it != b->currentVehicles.end();)
		{
			auto v = *it;
			if (this->vehicles.find(v.id) == this->vehicles.end())
			{
				LogWarning("{0} not found, but removal was successful..", v.id);
				v.clear();
				it = b->currentVehicles.erase(it);
				continue;
			}

			for (auto &e : v->equipment)
			{
				// We only can reload VehicleWeapon and VehicleEngine(?)
				if (e->type->type != EquipmentSlotType::VehicleWeapon &&
				    e->type->type != EquipmentSlotType::VehicleEngine) //  e->type->max_ammo == 0
				{
					continue;
				}
				// Only show events for vehicles owned by current player
				if (v->owner->name == getPlayer()->name)
				{
					if (e->reload(*this, base))
					{
						switch (e->type->type)
						{
							case EquipmentSlotType::VehicleEngine:
								fw().pushEvent(
								    new GameVehicleEvent(GameEventType::VehicleRefuelled, v));
								break;
							case EquipmentSlotType::VehicleWeapon:
								fw().pushEvent(
								    new GameVehicleEvent(GameEventType::VehicleRearmed, v));
								break;
							default:
								LogInfo("Implement the remaining messages for vehicle rearmed / "
								        "reloaded / refueled / whatever");
								break;
						}
					}
				}
			}

			++it;
		}
	}

	// Detection calculation stops when detection happens
	for (auto &b : current_city->buildings)
	{
		bool detected = b->ticksDetectionTimeOut > 0;
		b->updateDetection(*this, TICKS_PER_MINUTE * 5);
		if (b->ticksDetectionTimeOut > 0 && !detected)
		{
			break;
		}
	}
}

void GameState::updateDiplomacyCheck()
{
	// The original checks one organisation an hour, in turn: when its attitude to X-COM has
	// fallen by more than 15 since its last check, it may ask for compensation; then the check
	// remembers the attitude (doc/relations-bribes-spec.md 2.1)
	std::vector<StateRef<Organisation>> checked;
	for (auto &[id, org] : organisations)
	{
		if (id != civilian.id)
		{
			checked.emplace_back(this, id);
		}
	}
	if (checked.empty())
	{
		return;
	}
	diplomacyCheckIndex %= checked.size();
	auto org = checked[diplomacyCheckIndex++];
	if (org == player)
	{
		return;
	}
	const float relation = org->getRelationTo(player);
	const float lastCheck = org->long_term_relations[player];
	if (org->initiatesDiplomacy && !org->takenOver && lastCheck - relation > 15 && relation < 25 &&
	    randBoundsInclusive(rng, 0, 100) > (difficulty + 1) * 10)
	{
		fw().pushEvent(new GameOrganisationEvent(GameEventType::OrganisationRequestBribe, org));
	}
	org->long_term_relations[player] = relation;
}

void GameState::updateEndOfHour()
{
	updateDiplomacyCheck();
	for (auto &a : this->agents)
	{
		a.second->updateHourly(*this);
	}
	for (auto &lab : this->research.labs)
	{
		Lab::update(TICKS_PER_HOUR, {this, lab.second}, shared_from_this());
	}
	for (auto &c : this->cities)
	{
		c.second->hourlyLoop(*this);
	}
	for (auto &o : this->organisations)
	{
		o.second->updateInfiltration(*this);
	}
}

namespace
{
// The original's staff kinds and pool caps (doc/recruits-market-spec.md 1): agents (humans, hybrids
// and androids together), then the three kinds of scientist
struct ApplicantKind
{
	std::vector<UString> types;
	int cap;
};
const std::vector<ApplicantKind> applicantKinds = {
    {{"AGENTTYPE_X-COM_AGENT_HUMAN", "AGENTTYPE_X-COM_AGENT_HYBRID",
      "AGENTTYPE_X-COM_AGENT_ANDROID"},
     100},
    {{"AGENTTYPE_X-COM_BIOCHEMIST"}, 50},
    {{"AGENTTYPE_X-COM_QUANTUM_PHYSICIST"}, 50},
    {{"AGENTTYPE_X-COM_MECHANIC"}, 50}};
// Applicants come from organisations 2..22 of the original's order
const std::vector<UString> applicantOrigins = {
    "ORG_GOVERNMENT",    "ORG_MEGAPOL",          "ORG_CULT_OF_SIRIUS", "ORG_MARSEC",
    "ORG_SUPERDYNAMICS", "ORG_GENERAL_METRO",    "ORG_CYBERWEB",       "ORG_TRANSTELLAR",
    "ORG_SOLMINE",       "ORG_SENSOVISION",      "ORG_LIFETREE",       "ORG_NUTRIVEND",
    "ORG_EVONET",        "ORG_SANCTUARY_CLINIC", "ORG_NANOTECH",       "ORG_ENERGEN",
    "ORG_SYNTHEMESH",    "ORG_GRAVBALL_LEAGUE",  "ORG_PSYKE",          "ORG_DIABLO",
    "ORG_OSIRON"};
} // namespace

bool GameState::isApplicantType(const StateRef<AgentType> &type)
{
	for (const auto &kind : applicantKinds)
	{
		if (std::find(kind.types.begin(), kind.types.end(), type.id) != kind.types.end())
		{
			return true;
		}
	}
	return false;
}

void GameState::addApplicant(const UString &typeId, const UString &orgId)
{
	auto org = organisations.find(orgId);
	if (org == organisations.end())
	{
		return;
	}
	StateRef<City> humanCity = {this, "CITYMAP_HUMAN"};
	auto location = org->second->pickRandomBuilding(*this, humanCity);
	if (!location)
	{
		std::vector<StateRef<Building>> buildingsWithoutBases;
		for (auto &b : humanCity->buildings)
		{
			if (!b->base_layout)
			{
				buildingsWithoutBases.push_back(b);
			}
		}
		if (buildingsWithoutBases.empty())
		{
			return;
		}
		location = pickRandom(rng, buildingsWithoutBases);
	}
	auto a = agent_generator.createAgent(*this, {this, orgId}, {this, typeId});
	// Strip them of default equipment
	while (!a->equipment.empty())
	{
		a->removeEquipment(*this, a->equipment.front());
	}
	a->homeBuilding = location;
	a->city = location->city;
	a->enterBuilding(*this, location);
}

void GameState::updateApplicants()
{
	// The original's daily pool (doc/recruits-market-spec.md 1): up to a third of each kind's
	// applicants leave, up to 3 new ones of each kind arrive within the kind's cap, plus a hybrid
	// or an android when the Mutant Alliance or S.E.L.F. is not negative towards X-COM
	int agentTotal = 0;
	for (size_t kind = 0; kind < applicantKinds.size(); kind++)
	{
		const auto &types = applicantKinds[kind].types;
		std::vector<sp<Agent>> applicants;
		int staff = 0;
		for (auto &[id, agent] : agents)
		{
			if (agent->isDead() ||
			    std::find(types.begin(), types.end(), agent->type.id) == types.end())
			{
				continue;
			}
			if (agent->owner == player)
			{
				staff++;
			}
			else
			{
				applicants.push_back(agent);
			}
		}
		const int leaving = std::min((int)applicants.size(),
		                             randBoundsInclusive(rng, 0, (int)applicants.size() / 3 + 1));
		for (int i = 0; i < leaving; i++)
		{
			applicants[i]->die(*this, true);
			applicants[i]->handleDeath(*this);
		}
		const int remaining = (int)applicants.size() - leaving;
		const int arriving = std::min(randBoundsInclusive(rng, 0, 3),
		                              applicantKinds[kind].cap - (staff + remaining));
		for (int i = 0; i < arriving; i++)
		{
			addApplicant(
			    types.front(),
			    applicantOrigins[randBoundsInclusive(rng, 0, (int)applicantOrigins.size() - 1)]);
		}
		if (kind == 0)
		{
			agentTotal = staff + remaining + std::max(0, arriving);
		}
	}
	const std::vector<std::pair<UString, UString>> specials = {
	    {"ORG_MUTANT_ALLIANCE", "AGENTTYPE_X-COM_AGENT_HYBRID"},
	    {"ORG_S_E_L_F_", "AGENTTYPE_X-COM_AGENT_ANDROID"}};
	for (const auto &[orgId, typeId] : specials)
	{
		auto org = organisations.find(orgId);
		if (org == organisations.end() || org->second->getRelationTo(player) < 0)
		{
			continue;
		}
		const int arriving = std::min(randBoundsInclusive(rng, 0, 1), 100 - agentTotal);
		for (int i = 0; i < arriving; i++)
		{
			addApplicant(typeId, orgId);
			agentTotal++;
		}
	}
}

void GameState::updateEndOfDay()
{
	for (auto &b : this->player_bases)
	{
		for (auto &f : b.second->facilities)
		{
			if (f->buildTime > 0)
			{
				f->buildTime--;
				if (f->buildTime == 0)
				{
					fw().pushEvent(
					    new GameFacilityEvent(GameEventType::FacilityCompleted, b.second, f));
				}
			}
		}
	}
	for (auto &o : this->organisations)
	{
		o.second->updateVehicleAgentPark(*this);
		o.second->updateDailyInfiltrationHistory();
		if (o.second->initiatesDiplomacy)
		{
			o.second->setRaidMissions(*this, current_city);
		}
	}
	updateApplicants();
	for (auto &a : this->agents)
	{
		a.second->updateDaily(*this);
	}
	for (auto &c : this->cities)
	{
		c.second->dailyLoop(*this);
	}

	// Check if today is the first day of the week (monday).
	// In that case, do not show the daily report as it's already part of the weekly report
	// event
	if (this->gameTime.getMonthDay() != this->gameTime.getFirstDayOfCurrentWeek())
		fw().pushEvent(new GameEvent(GameEventType::DailyReport));
}

// Spawns alien reinforcements in CITYMAP_ALIEN based on the weekly UFO_GROWTH_<week> list,
// capped by UFO_GROWTH_LIMIT minus the alien fleet already present.
void GameState::updateUfoGrowth(bool gameStart)
{
	const int week = static_cast<int>(this->gameTime.getWeek());

	// TODO: Make this query the UFOGrowth::week value?
	auto growthIt = this->ufo_growth_lists.find(format("UFO_GROWTH_{0}", week));
	if (growthIt == this->ufo_growth_lists.end())
	{
		growthIt = this->ufo_growth_lists.find("UFO_GROWTH_DEFAULT");
	}
	if (growthIt == this->ufo_growth_lists.end())
	{
		LogWarning("No valid UFO growth lists found");
		return;
	}
	const auto &growth = growthIt->second;

	const auto limitIt = this->ufo_growth_lists.find("UFO_GROWTH_LIMIT");
	if (limitIt == this->ufo_growth_lists.end())
	{
		return;
	}
	const auto &limit = limitIt->second;

	StateRef<City> alienCity = {this, "CITYMAP_ALIEN"};
	if (!alienCity)
	{
		LogError("updateUfoGrowth: CITYMAP_ALIEN not found");
		return;
	}
	StateRef<Organisation> alienOrg = {this, "ORG_ALIEN"};

	bool hasSpawner = false;
	bool spawnerAlive = false;
	for (const auto &b : alienCity->buildings)
	{
		if (b->function->spawnsUfos)
		{
			hasSpawner = true;
			spawnerAlive = spawnerAlive || b->isAlive();
		}
	}
	// At game start no building has counted its tiles yet (initState links the scenery later),
	// so every spawner looks destroyed; the first week's UFOs must still be made
	if (hasSpawner && !spawnerAlive && !gameStart)
	{
		return;
	}

	// Start with the per-type cap from UFO_GROWTH_LIMIT, then subtract the alien fleet
	// already present in CITYMAP_ALIEN to get the remaining spawn allowance.
	std::map<UString, int> vehicleAllowance;
	for (const auto &entry : limit->vehicleTypeList)
	{
		vehicleAllowance[entry.first] += entry.second;
	}
	for (const auto &vp : this->vehicles)
	{
		const auto &v = vp.second;
		if (v->owner == alienOrg && v->city == alienCity)
		{
			vehicleAllowance[v->type.id] -= 1;
		}
	}

	for (const auto &entry : growth->vehicleTypeList)
	{
		const UString &vtId = entry.first;
		const int requested = entry.second;

		if (this->vehicle_types.find(vtId) == this->vehicle_types.end())
		{
			continue;
		}
		const int toAdd = std::min(requested, vehicleAllowance[vtId]);
		if (toAdd <= 0)
		{
			continue;
		}

		StateRef<VehicleType> vt = {this, vtId};
		for (int i = 0; i < toAdd; i++)
		{
			const Vec3<float> pos = {
			    static_cast<float>(randBoundsExclusive(rng, 20, 120)),
			    static_cast<float>(randBoundsExclusive(rng, 20, 120)),
			    static_cast<float>(alienCity->size.z - 1),
			};
			alienCity->placeVehicle(*this, vt, alienOrg, pos, 0.0f);
		}
	}
}

// Runs the weekly market simulation across vehicle_types, vehicle_equipment, vehicle_ammo
// and agent_equipment, updating stock and price per item via EconomyInfo::update.
void GameState::updateItemMarket()
{
	for (auto &entry : economy)
	{
		entry.second.update(*this);
	}
}

std::vector<UString> GameState::getMarketAnnouncement()
{
	// The original lists the agent equipment (bar clips), vehicle equipment and vehicles that come
	// on the market this week; vehicle ammunition is never announced
	// (doc/recruits-market-spec.md 2)
	std::vector<UString> items;
	const int week = static_cast<int>(gameTime.getWeek());
	auto announced = [&](const UString &id)
	{
		auto it = economy.find(id);
		return it != economy.end() && it->second.weekAvailable == week && it->second.maxStock > 0 &&
		       it->second.minStock <= it->second.maxStock;
	};
	for (auto &[id, item] : agent_equipment)
	{
		if (item->type != AEquipmentType::Type::Ammo && announced(id))
		{
			items.push_back(format("{0} ({1})", item->name, item->manufacturer->name));
		}
	}
	for (auto &[id, item] : vehicle_equipment)
	{
		if (announced(id))
		{
			items.push_back(format("{0} ({1})", item->name, item->manufacturer->name));
		}
	}
	for (auto &[id, item] : vehicle_types)
	{
		if (announced(id))
		{
			items.push_back(format("{0} ({1})", item->name, item->manufacturer->name));
		}
	}
	return items;
}

void GameState::updateEndOfWeek(bool gameStart)
{
	updateOrgFinances();

	updateUfoGrowth(gameStart);
	updateItemMarket();
	if (gameStart)
	{
		// The market starts over at new game: base prices and one restock
		// (doc/recruits-market-spec.md 2)
		for (auto &entry : economy)
		{
			entry.second.reset(*this);
		}
	}
	else
	{
		auto announcement = getMarketAnnouncement();
		if (!announcement.empty())
		{
			auto event = new GameMarketEvent();
			event->items = announcement;
			fw().pushEvent(event);
		}
	}

	fw().pushEvent(new GameEvent(GameEventType::WeeklyReport));
	weeklyPlayerUpdate();

	if (!gameStart)
	{
		int maxOrgTechLevel = 1;
		for (auto &es : equipment_sets)
		{
			if (es.second->type == EquipmentSet::Type::Human)
			{
				maxOrgTechLevel = std::max(maxOrgTechLevel, es.second->min_score);
			}
		}
		for (auto &[id, org] : organisations)
		{
			if (id != player.id && id != aliens.id && id != civilian.id)
			{
				org->tech_level = std::min(org->tech_level + 1, maxOrgTechLevel);
			}
		}

		for (auto &c : this->cities)
		{
			c.second->weeklyLoop(*this);
		}
	}
}

void GameState::weeklyPlayerUpdate()
{
	// Player government income
	if (!fundingTerminated)
	{
		if (government->isRelatedTo(player) == Organisation::Relation::Hostile ||
		    totalScore.getTotal() < -2400)
		{
			fundingTerminated = true;
			player->income = 0;
		}
		else
		{
			int income = player->income;
			previousWeekIncome = player->income;

			// Reduce this week's income if government doesn't have enough funds
			const int availableGovFunds = government->balance / 2;
			if (availableGovFunds < income)
			{
				income = (availableGovFunds < 0) ? 0 : availableGovFunds;
			}

			// Actual money transfer
			player->balance += income;
			government->balance -= income;

			const int fundingModifier = calculateFundingModifier();
			if (fundingModifier != 0)
			{
				player->income += player->income / fundingModifier;
			}
		}
	}

	// Player overheads: salary and base upkeep
	int totalSalary = 0;
	for (const auto &a : agents)
	{
		if (a.second->owner == player)
		{
			auto it = agent_salary.find(a.second->type->role);
			if (it != agent_salary.end())
			{
				totalSalary += it->second;
			}
		}
	}

	int basesCosts = 0;
	for (const auto &b : player_bases)
	{
		for (const auto &f : b.second->facilities)
		{
			basesCosts += f->type->weeklyCost;
		}
	}
	player->balance = player->balance - totalSalary - basesCosts;
}

// Recalculates AI organization and civilian finances, updating budgets and salaries
void GameState::updateOrgFinances()
{
	// TODO: remove hardcoded references
	auto humanCity = cities["CITYMAP_HUMAN"];

	humanCity->populationWorking = 0;
	// Game resets only Government income, it's not right logically but will keep it to match OG
	government->income = 0;

	// Step 1. Everybody gets paid according to the current rates
	int totalCivilianIncome = 0;
	for (auto &[id, org] : organisations)
	{
		if (id != player.id && id != aliens.id)
		{
			for (auto &b : org->buildings)
			{
				// validate the original data
				if (b->currentWage < 0)
					b->currentWage = 0;

				org->income += b->calculateIncome();
				humanCity->populationWorking += b->currentWorkforce;
				totalCivilianIncome += b->currentWage * b->currentWorkforce;
			}
			org->balance += org->income;
		}
	}
	humanCity->averageWage =
	    (humanCity->populationWorking) ? totalCivilianIncome / humanCity->populationWorking : 1;

	// Step 2. Government additionally gets 10% of civilian income as taxes
	government->balance += totalCivilianIncome / 10;

	// Step 3. Calculate civilians leaving work because of the low wage
	const int minimumWage = std::max(humanCity->averageWage, 30);
	for (auto &b : humanCity->buildings)
	{
		if (b->currentWage < minimumWage)
		{
			const int satisfiedWorkers = b->currentWorkforce * b->currentWage / minimumWage;
			const int workersLeaving = b->currentWorkforce - satisfiedWorkers;
			b->currentWorkforce = satisfiedWorkers;
			humanCity->populationWorking -= workersLeaving;
			humanCity->populationUnemployed += workersLeaving;
		}
	}

	// Step 4. Civilians will try to apply for a new job (up to 5 times)
	// Workforce initially expect 20% higher wages to be re-hired, but will reduce demands
	int expectedWage = humanCity->averageWage * 12 / 10;
	const int defaultSalary = humanCity->civilianSalary;
	for (int attempt = 0; attempt < 5; ++attempt)
	{
		// Check if there's still civilians without work
		if (humanCity->populationUnemployed <= 0)
			break;

		for (auto &b : humanCity->buildings)
		{
			if (b->currentWage > expectedWage)
			{
				int workersJoining = humanCity->populationUnemployed;
				if (b->currentWage < defaultSalary * 30 / 100)
				{
					workersJoining = 0;
				}
				else if (b->currentWage < defaultSalary * 75 / 100)
				{
					// std::min so we can't overflow here
					workersJoining = workersJoining * std::min(b->currentWage, 100) / 100;
					// fall-through was intended
					if (b->currentWage < defaultSalary * 60 / 100)
						workersJoining /= 10;
					if (b->currentWage < defaultSalary * 45 / 100)
						workersJoining /= 20;
				}

				// make sure there's room for everybody
				workersJoining =
				    std::min(workersJoining, b->maximumWorkforce - b->currentWorkforce);

				if (workersJoining)
				{
					b->currentWorkforce += workersJoining;
					humanCity->populationWorking += workersJoining;
					humanCity->populationUnemployed -= workersJoining;
				}
			}
		}
		// Reduce demands by 10%
		expectedWage -= humanCity->averageWage / 10;
	}

	// Step 5. Adjust the building wages to attract new workers
	for (auto &b : humanCity->buildings)
	{
		// Skip calculations if building has no space for workers (e.g. destroyed)
		if (b->maximumWorkforce == 0)
		{
			continue;
		}

		const int maximum = b->maximumWorkforce;
		const int current = b->currentWorkforce;
		const int profitabilityLimit = b->incomePerCapita - b->maintenanceCosts / maximum;
		double wage = b->currentWage;

		if (current < maximum * 60 / 100)
		{
			// severely understaffed, biggest salary bump
			wage *= 1.2;
		}
		else if (current < maximum * 80 / 100)
		{
			wage *= 1.1;
		}
		else if (current < maximum * 90 / 100)
		{
			wage *= 1.05;
		}
		else if (current == maximum)
		{
			// if we're at 100% capacity reduce the salary
			wage *= 0.95;
		}

		// make sure we're not losing money
		b->currentWage = (wage < profitabilityLimit) ? wage : profitabilityLimit;
	}
}

int GameState::calculateFundingModifier() const
{
	int fundingModifier = 0;
	const int totalRating = weekScore.getTotal();
	for (const auto &threshold : weekly_rating_rules)
	{
		// If score threshold is negative or 0, then use it if our value is smaller
		// (i.e. -2400 rating uses -1600 threshold)

		// If score threshold is positive, then score has to be higher
		// (i.e. 10000 rating uses 6400's value)
		int scoreThreshold = threshold.first;
		int modifier = threshold.second;

		if ((scoreThreshold <= 0 && totalRating < scoreThreshold) ||
		    (scoreThreshold > 0 && totalRating > scoreThreshold))
		{
			fundingModifier = modifier;
			break;
		}
	}
	return fundingModifier;
}

void GameState::updateTurbo()
{
	if (!this->canTurbo())
	{
		LogError("Called when canTurbo() is false");
	}
	unsigned ticksToUpdate = TURBO_TICKS;
	// Turbo always re-aligns to TURBO_TICKS (5 minutes)
	unsigned int align = this->gameTime.getTicks() % TURBO_TICKS;
	if (align != 0)
	{
		ticksToUpdate -= align;
	}
	this->update(ticksToUpdate);
	this->updateAfterTurbo();
}

void GameState::updateAfterTurbo()
{
	for (auto &v : this->vehicles)
	{
		if (v.second->city != current_city)
		{
			continue;
		}
		if (v.second->type->aggressiveness > 0)
		{
			continue;
		}
		v.second->update(*this, randBoundsExclusive(rng, (unsigned)0, 20 * TICKS_PER_SECOND));
	}
}

void GameState::updateBeforeBattle()
{
	// Save time to roll back to
	gameTimeBeforeBattle = GameTime(gameTime.getTicks());
	// Some useless event just to know if something was reported
	eventFromBattle = GameEventType::None;
}

void GameState::updateAfterBattle()
{
	gameTime = GameTime(gameTimeBeforeBattle.getTicks());
	gameTimeBeforeBattle = GameTime(0);

	switch (eventFromBattle)
	{
		case GameEventType::MissionCompletedBuildingAlien:
		{
			fw().pushEvent(new GameEvent(eventFromBattle));
			break;
		}
		case GameEventType::MissionCompletedBuildingNormal:
		{
			fw().pushEvent(new GameBuildingEvent(eventFromBattle, missionLocationBattleBuilding));
			break;
		}
		case GameEventType::MissionCompletedBase:
		{
			fw().pushEvent(new GameBaseEvent(eventFromBattle, missionLocationBattleBuilding->base));
			break;
		}
		case GameEventType::BaseDestroyed:
		{
			auto building = missionLocationBattleBuilding;
			fw().pushEvent(new GameSomethingDiedEvent(eventFromBattle, eventFromBattleText,
			                                          "bySomeone", building->crewQuarters));
			break;
		}
		case GameEventType::MissionCompletedBuildingRaid:
		{
			fw().pushEvent(new GameBuildingEvent(eventFromBattle, missionLocationBattleBuilding));
			break;
		}
		case GameEventType::MissionCompletedVehicle:
		case GameEventType::GameWon:
		case GameEventType::GameLost:
		{
			fw().pushEvent(new GameEvent(eventFromBattle));
			break;
		}
		default:
			break;
	}
}

void GameState::logEvent(GameEvent *ev)
{
	if (messages.size() == MAX_MESSAGES)
	{
		messages.pop_front();
	}
	Vec3<int> location = EventMessage::NO_LOCATION;
	if (GameVehicleEvent *gve = dynamic_cast<GameVehicleEvent *>(ev))
	{
		location = gve->vehicle->position;
	}
	else if (GameBuildingEvent *gve = dynamic_cast<GameBuildingEvent *>(ev))
	{
		location = {gve->building->bounds.p0.x, gve->building->bounds.p0.y, 1};
	}
	else if (GameAgentEvent *gae = dynamic_cast<GameAgentEvent *>(ev))
	{
		if (gae->agent->unit)
		{
			location = gae->agent->unit->position;
		}
		else
		{
			location = gae->agent->position;
		}
	}
	else if (GameBaseEvent *gbe = dynamic_cast<GameBaseEvent *>(ev))
	{
		location =
		    Vec3<int>(gbe->base->building->bounds.p0.x + gbe->base->building->bounds.p1.x,
		              gbe->base->building->bounds.p0.y + gbe->base->building->bounds.p1.y, 1) /
		    2;
	}
	else if (GameSomethingDiedEvent *gsde = dynamic_cast<GameSomethingDiedEvent *>(ev))
	{
		location = gsde->location;
	}
	// TODO: Other event types
	messages.emplace_back(EventMessage{gameTime, ev->message(), location});
}

uint64_t getNextObjectID(GameState &state, const UString &objectPrefix)
{
	std::lock_guard<std::mutex> l(state.objectIdCountLock);
	return state.objectIdCount[objectPrefix]++;
}

int GameScore::getTotal() const
{
	return tacticalMissions + researchCompleted + alienIncidents + craftShotDownUFO +
	       craftShotDownXCom + incursions + cityDamage;
}

void GameScore::reset()
{
	tacticalMissions = 0;
	researchCompleted = 0;
	alienIncidents = 0;
	craftShotDownUFO = 0;
	craftShotDownXCom = 0;
	incursions = 0;
	cityDamage = 0;
}

void GameState::loadMods()
{
	auto mods = split(Options::modList.get(), ":");
	for (const auto &modString : mods)
	{
		LogWarning("loading mod \"{0}\"", modString);
		auto modPath = Options::modPath.get() + "/" + modString;
		auto _modInfo = ModInfo::getInfo(modPath);
		if (!_modInfo)
		{
			LogError("Failed to load ModInfo for mod \"{0}\"", modString);
			continue;
		}
		const auto &modInfo = *_modInfo;
		LogInfo("Loaded modinfo for mod ID \"{0}\"", modInfo.getID());
		if (modInfo.getStatePath() != "")
		{
			auto modStatePath = modPath + "/" + modInfo.getStatePath();
			LogInfo("Loading mod gamestate \"{0}\"", modStatePath);

			if (!this->loadGame(modStatePath))
			{
				LogError("Failed to load mod ID \"{0}\"", modInfo.getID());
			}
		}

		auto _language = getModLanguageInfo(modInfo);
		LogInfo("Loading mod language");
		if (_language)
		{
			const auto language = *_language;
			LogWarning("Loading mod language {0}", language.ID);
			if (!language.patch.empty())
			{
				const auto patchPath = modPath + "/" + language.patch;
				LogInfo("Loading mod language patch \"{0}\"", patchPath);
				if (!this->loadGame(patchPath))
				{
					LogError("Failed to load mod language patch \"{0}\"", patchPath);
				}
			}
		}
		LogInfo("Loading mod language complete");

		const auto &difficultySubmods = modInfo.getDifficultySubmods();
		const auto difficultySubmodIt = difficultySubmods.find(this->difficulty);
		if (difficultySubmodIt != difficultySubmods.end())
		{
			const auto &difficultySubmodPath = difficultySubmodIt->second;
			LogInfo("Loading difficulty-{0} submod \"{1}\" for mod \"{2}\"", this->difficulty,
			        difficultySubmodPath, modInfo.getID());
			if (!this->appendGameState(difficultySubmodPath))
			{
				LogError("Failed to load difficulty-{0} submod \"{1}\" for mod \"{2}\"",
				         this->difficulty, difficultySubmodPath, modInfo.getID());
			}
		}
	}
}

bool GameState::appendGameState(const UString &gamestatePath)
{
	LogInfo("Appending gamestate \"{0}\"", gamestatePath);
	auto systemPath = fw().data->fs.resolvePath(gamestatePath);
	return this->loadGame(systemPath);
}
}; // namespace OpenApoc
