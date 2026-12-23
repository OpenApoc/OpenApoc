#pragma once

#include "game/state/gametime.h"
#include "game/state/stateobject.h"
#include "library/rect.h"
#include "library/vec.h"
#include <list>
#include <set>

namespace OpenApoc
{

// After a detection a building is not examined again for this long
static const unsigned int TICKS_DETECTION_TIMEOUT = 6 * TICKS_PER_HOUR;
// Buildings examined for aliens every 5 minutes
static const int BUILDINGS_PER_DETECTION_RUN = 5;
// Aliens move to buildings whose centre is at most this many tiles away on each axis
static const int ALIEN_MOVEMENT_RANGE = 14;
// and choose among at most this many of them
static const size_t ALIEN_MOVEMENT_MAX_CANDIDATES = 15;
// How frequently building attack events are emitted
static const unsigned int TICKS_ATTACK_EVENT_TIMEOUT = TICKS_PER_HOUR;

class BuildingDef;
class Agent;
class Organisation;
class Vehicle;
class AgentType;
class Base;
class BattleMap;
class BaseLayout;
class City;
class Cargo;
class UfopaediaEntry;
class ResearchTopic;

class BuildingFunction : public StateObject<BuildingFunction>
{
  public:
	UString name;
	int baseCost = 0;
	int baseIncome = 0;
	int workersPerTile = 0;
	int agentSpawnType = 0;
	int investmentValue = 0;
	int prestige = 0;
	int infiltrationSpeed = 0;
	int detectionWeight = 0;
	// Percentage applied to the civilian score of a battle here (doc/first-infestation-spec.md 7)
	int civilianPercent = 100;
	bool spawnsUfos = false;
	StateRef<UfopaediaEntry> ufopaedia_entry;
};

class Building : public StateObject<Building>, public std::enable_shared_from_this<Building>
{
  public:
	UString name;
	StateRef<City> city;
	StateRef<BuildingFunction> function;
	StateRef<Organisation> owner;
	Rect<int> bounds;
	StateRef<BaseLayout> base_layout;
	StateRef<Base> base;
	StateRef<BattleMap> battle_map;
	std::map<StateRef<AgentType>, int> preset_crew;
	std::map<StateRef<AgentType>, int> current_crew;

	std::set<StateRef<Vehicle>> currentVehicles;
	std::set<StateRef<Agent>> currentAgents;
	std::list<Cargo> cargo;

	// Building economy data
	bool isPurchesable = false;
	int purchasePrice = 0;
	int maintenanceCosts = 0;
	int maximumWorkforce = 0;
	int currentWorkforce = 0;
	int incomePerCapita = 0;
	int currentWage = 0;
	int investment = 0;
	int prestige = 0;

	uint64_t timeOfLastAttackEvent = 0;
	unsigned ticksDetectionTimeOut = 0;
	// Unused since detection follows the original game; kept so old saves load
	unsigned ticksDetectionAttemptAccumulated = 0;
	bool detected = false;
	int pendingInvestigatorCount = 0;
	// Unlocks when successful at raiding this
	std::list<StateRef<ResearchTopic>> researchUnlock;
	// Access to building
	StateRef<ResearchTopic> accessTopic;
	// Victory when successful at raiding this
	bool victory = false;
	// Initial alien building
	bool initialInfiltration = false;

	// may fire a 'commence investigation' event
	void decreasePendingInvestigatorCount(GameState &state);
	bool hasAliens() const;
	void countDownDetectionTimeOut(unsigned int ticks);
	void updateCargo(GameState &state);
	// The original game's detection value of this building's aliens
	// (doc/first-infestation-spec.md section 9)
	int getDetectionValue(GameState &state) const;
	// One detection examination; returns true if the aliens here were detected
	bool detect(GameState &state);
	void alienGrowth(GameState &state);
	void alienMovement(GameState &state);
	// Where this building's aliens would move to; none if there is no candidate
	StateRef<Building> pickAlienMovementTarget(GameState &state) const;
	// After a battle here: all aliens left move to one movement target, if there is one
	void moveAllAliensAway(GameState &state);
	void initBuilding(GameState &state);
	unsigned countActiveTiles() const;
	// Sum of the value of the general (non-road, non-tube) scenery over the building's footprint,
	// levels 0..9, as the original counts it (doc/first-infestation-spec.md section 4)
	int currentStructure() const;
	// The building's centre as the original computes it, x0 + (x1 - x0) / 2 with x1 inclusive
	// (doc/first-infestation-spec.md section 4)
	Vec2<int> getOriginalCentre() const;
	// At least 10% of the building's original structure still stands. The original game requires
	// this of UFO infiltration and alien movement targets (doc/first-infestation-spec.md 4 and 6).
	bool isAtLeastTenPercentIntact() const;
	void updateWorkforce();
	int calculateIncome() const;

	void underAttack(GameState &state, StateRef<Organisation> attacker);

	void collapse(GameState &state);
	void buildingPartChange(GameState &state, Vec3<int> part, bool intact);
	int getAverageConstitution() const;
	bool isAlive() const;
	bool occupied() const;

	// Following members are not serialized, but rather are set in City::initCity method

	Vec3<int> crewQuarters = {-1, -1, -1};
	Vec3<int> carEntranceLocation = {-1, -1, -1};
	std::set<Vec3<int>> landingPadLocations;
	std::set<Vec3<int>> buildingParts;
	// Structure of the intact building: currentStructure() of the city's initial tiles, as the
	// original computes it at new game (doc/first-infestation-spec.md section 4)
	int originalStructure = 0;
};

}; // namespace OpenApoc
