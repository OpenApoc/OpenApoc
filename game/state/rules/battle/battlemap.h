#pragma once

#include "game/state/battle/battle.h"
#include "game/state/stateobject.h"
#include "game/state/tilemap/tilemap.h"
#include "library/sp.h"
#include <list>
#include <map>
#include <set>
#include <vector>

namespace OpenApoc
{

class Building;
class AgentType;
class Agent;
class Organisation;
class Vehicle;
class BattleMapPartType;
class BattleMapSector;

class BattleMap : public StateObject<BattleMap>
{

  public:
	// Different ways to alter map size for generation
	enum class GenerationSize
	{
		// Subtract 1 from larger map side
		Small = 0,
		// Standard size
		Normal = 1,
		// Add 1 to random map side
		Large = 2,
		// Add 2 to random map side
		VeryLarge = 3,
		// Add 2 to smaller map side
		Maximum = 4
	};

	BattleMap() = default;
	~BattleMap() override = default;

	UString id;

	Vec3<int> chunk_size = {0, 0, 0};
	Vec3<int> max_battle_size = {0, 0, 0};
	// The original's map size in chunks for 0-14, 15-29 and 30+ units (non-civilians plus half the
	// civilians); empty when not known (doc/first-infestation-spec.md section 7)
	std::vector<Vec3<int>> sizes_by_unit_count;

	std::map<MapDirection, bool> allow_entrance;
	std::map<MapDirection, bool> allow_exit;
	int entrance_level_min = 0;
	int entrance_level_max = 0;
	int exit_level_min = 0;
	int exit_level_max = 0;

	std::set<Vec3<int>> exitsX;
	std::set<Vec3<int>> exitsY;

	int reinforcementsInterval = 0;

	std::list<UString> tilesets;
	StateRef<BattleMapPartType> destroyed_ground_tile;
	std::vector<StateRef<BattleMapPartType>> rubble_left_wall;
	std::vector<StateRef<BattleMapPartType>> rubble_right_wall;
	std::vector<StateRef<BattleMapPartType>> rubble_feature;
	std::vector<StateRef<BattleMapPartType>> exit_grounds;

	StateRefMap<BattleMapSector> sectors;

	// Aliens joining a battle from a crew, or from a building's aliens if a building is given
	// (which then loses them); unitsAlready counts the units already in the battle
	static std::list<StateRef<AgentType>>
	pickBattleAliens(GameState &state, const std::map<StateRef<AgentType>, int> &aliens,
	                 StateRef<Building> building, int unitsAlready, float multiplier);

  private:
	static sp<Battle> createBattle(GameState &state, StateRef<Organisation> opponent,
	                               std::list<StateRef<Agent>> &player_agents,
	                               const std::map<StateRef<AgentType>, int> *aliens,
	                               StateRef<Vehicle> player_craft, StateRef<Vehicle> target_craft);

	static sp<Battle> createBattle(GameState &state, StateRef<Organisation> opponent,
	                               std::list<StateRef<Agent>> &player_agents,
	                               const std::map<StateRef<AgentType>, int> *aliens,
	                               const int *guards, const int *civilians,
	                               StateRef<Vehicle> player_craft,
	                               StateRef<Building> target_building);

	sp<Battle> createBattle(GameState &state, StateRef<Organisation> propertyOwner,
	                        StateRef<Organisation> opponent, std::list<StateRef<Agent>> &agents,
	                        StateRef<Vehicle> player_craft, Battle::MissionType mission_type,
	                        StateRef<Building> mission_location_building,
	                        StateRef<Vehicle> mission_location_vehicle);

	// With originalSize, the map is built at that size (the original's choice by unit count)
	bool generateMap(std::vector<sp<BattleMapSector>> &sec_map, Vec3<int> &size, GameState &state,
	                 GenerationSize genSize, const Vec3<int> *originalSize = nullptr);

  public:
	// The original's size for a battle with this many units (non-civilians, civilians); null when
	// the map has no size table
	const Vec3<int> *getOriginalSize(int nonCivilians, int civilians) const;
	// The original's number of civilians in a battle at this building, given the number of other
	// units already in it
	static int getCivilianCount(GameState &state, StateRef<Building> building, int otherUnits);
	static constexpr int MAX_CIVILIANS_IN_BATTLE = 20;

  private:
	bool generateBase(std::vector<sp<BattleMapSector>> &sec_map, Vec3<int> &size, GameState &state,
	                  StateRef<Building> mission_location);

	sp<Battle> fillMap(std::vector<std::list<std::pair<Vec3<int>, sp<BattleMapPart>>>> &doors,
	                   bool &spawnCivilians, std::vector<sp<BattleMapSector>> sec_map,
	                   Vec3<int> size, GameState &state, StateRef<Organisation> propertyOwner,
	                   StateRef<Organisation> target_organisation,
	                   std::list<StateRef<Agent>> &agents, StateRef<Vehicle> player_craft,
	                   Battle::MissionType mission_type,
	                   StateRef<Building> mission_location_building,
	                   StateRef<Vehicle> mission_location_vehicle);

	void linkDoors(sp<Battle> b,
	               std::vector<std::list<std::pair<Vec3<int>, sp<BattleMapPart>>>> doors,
	               GameState &state);

	void fillSquads(sp<Battle> b, bool spawnCivilians, GameState &state,
	                std::list<StateRef<Agent>> &agents);

	void initNewMap(sp<Battle> b);

	void unloadTiles();

	void loadTilesets(GameState &state) const;
	static void unloadTilesets(GameState &state);

	friend class Battle;
};
} // namespace OpenApoc
