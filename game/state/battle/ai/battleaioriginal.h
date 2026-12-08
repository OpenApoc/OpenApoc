#pragma once

#include "game/state/battle/ai/brainmodel.h"
#include "game/state/stateobject.h"
#include "library/sp.h"
#include "library/strings.h"
#include "library/vec.h"
#include <array>
#include <list>
#include <map>
#include <set>
#include <vector>

namespace OpenApoc
{

class GameState;
class Battle;
class BattleUnit;
class BattleItem;
class AEquipment;
class AEquipmentType;
class Organisation;
class DamageType;
enum class BattleUnitType;
enum class BodyPart;
enum class PsiStatus;

// The original game's battle AI (doc/battle-ai-spec.md): a squad layer and a unit layer that
// score candidate actions with a learned model, an enemy memory per organisation, enemy groups,
// a danger map, danger-weighted routes over line-of-sight blocks, learning from graded orders,
// an item layer (weapons, grenades, gadgets, pick-ups and whom to attack) and a psionic layer.
// Gunfire at the chosen target and morale are the game's own, as in the original.
//
// Its per-battle state is not saved: after loading a battle the AI starts with an empty memory.
// What it has learned (experiences, weapon tables) is kept in files across games, as the
// original's BRAIN, EXPERIEN and WEAPEXP files were: it is not reset by a new game or a load.
class BattleAIOriginal
{
  public:
	// Original time units: 36 per second
	using Ticks = int64_t;

	// One of the original's battle-time ticks, in OpenApoc ticks
	static constexpr int OG_TICK = 4;

	BattleAIOriginal();

	// Decisions carried out so far (for checks and logs)
	int squadDecisions = 0;
	int unitDecisions = 0;
	int experiencesGraded = 0;
	int itemActions = 0;
	int psiAttacks = 0;

	~BattleAIOriginal();

	void update(GameState &state, unsigned int ticks);
	void beginTurn(GameState &state, StateRef<Organisation> org);

	// A unit was hurt (damage to health, after armour); updates tallies and weapon tables
	void unitHit(GameState &state, BattleUnit &victim, StateRef<BattleUnit> attacker,
	             StateRef<DamageType> damageType, BodyPart part, int damage, int nominalDamage);
	// A unit was stunned or killed
	void unitDown(GameState &state, BattleUnit &victim, StateRef<BattleUnit> attacker, bool dead);
	// The battle ended: rebuild the model when anything was learned
	void battleEnded(GameState &state);
	// The unit had a move or attack order a moment ago: it should not turn on its own yet
	bool reactionsPaused(const BattleUnit &u) const;

	// Learning data, kept in the battle AI directory (not in saved games): load it into
	// GameState, the factory data where there is none; write it back (the experiences only when
	// asked)
	static void loadLearningData(GameState &state);
	static void saveLearningData(const GameState &state, bool experiences);
	static std::vector<BrainExperience> readExperiences(const GameState &state);
	static void writeExperiences(GameState &state, const std::vector<BrainExperience> &records);

  private:
	// What one organisation remembers about one unit (spec 7, "Enemy memory")
	class Memory
	{
	  public:
		Ticks lastSeen = -1;
		int block = -1;
		int movement = 0;
		std::array<StateRef<DamageType>, 2> weapons;
		int damage = 0;
		Ticks seenUntil = -1;
	};

	class Order
	{
	  public:
		int slot = -1;
		int action = 0;
		int row = 0;
		float value = 0.0f;
		bool best = false;
		Ticks deadline = 0;
		bool hasTarget = false;
		Vec3<int> target = {0, 0, 0};
		int moveKind = 0;
	};

	class UnitData
	{
	  public:
		std::map<UString, Memory> memory; // by observing organisation id
		bool individual = false;
		Order squadOrder;
		Order unitOrder;
		std::list<int> targetedBy; // experience slots of orders aimed at this unit
		int hitsMade = 0;
		int hitsTaken = 0;
		Vec3<int> startPosition = {0, 0, 0};
		int squad = -1;
		// Walking to an item to take it (the original's order state 3)
		bool fetching = false;
		Vec3<int> fetchTarget = {0, 0, 0};
		// No turning on its own until then (the original's countdown +0x28A)
		Ticks pausedUntil = 0;
	};

	class Slot
	{
	  public:
		int state = 0; // 0 free, 1 waiting for its outcome
		BrainExperience experience;
		bool unitOrder = false;
		float dealt = 0.0f;
		float taken = 0.0f;
	};

	class Groups
	{
	  public:
		std::vector<Vec3<float>> centres; // remembered centre of each group
		std::map<UString, int> groupOf;   // unit id -> group
	};

	class Candidate
	{
	  public:
		int action = 0;
		int group = -1;
		float value = 0.0f;
		std::array<int, BRAIN_MAX_INPUTS> inputs = {};
		int inputCount = 0;
		bool hasTarget = false;
		Vec3<int> target = {0, 0, 0};
		std::map<UString, Vec3<int>> memberTargets; // intercept
	};

	class SquadCycle
	{
	  public:
		size_t orgIndex = 0;
		size_t squadIndex = 0;
		int stage = 0;
		int group = 0;
		bool started = false;
		Candidate best;
		Candidate drawn;
		float total = 0.0f;
	};

	// One item a unit could use, pick up or take (spec 8, "Item layer")
	class ItemOption
	{
	  public:
		sp<AEquipment> item;
		sp<BattleItem> ground;       // the item lies on the ground
		StateRef<BattleUnit> holder; // another unit carries it
		bool mine = false;
		bool enemy = false;
		float value = 0.0f;
		sp<AEquipment> clip;    // clip to load into a gun
		bool hasTarget = false; // explosive target point found
		Vec3<int> target = {0, 0, 0};
	};

	// The item layer's pass over one organisation
	class ItemPass
	{
	  public:
		size_t orgIndex = 0;
		bool started = false;
		std::vector<UString> pending;
		// Per item, in the order first valued: the unit that values it most, and how
		std::vector<std::pair<UString, ItemOption>> best;
		std::map<const AEquipment *, size_t> bestIndex;
	};

	class RouteResult
	{
	  public:
		int reached = 0; // 2 reached, 1 nearest block, 0 nothing
		std::vector<int> path;
		int sumCost = 0;
		int sumCostDanger = 0;
	};

	BrainModel model;
	bool initialised = false;
	bool learned = false;
	uint64_t ticksAccumulated = 0;
	Ticks now = 0;
	std::vector<StateRef<Organisation>> orgs; // organisations the AI controls
	std::map<UString, UnitData> units;
	std::array<Slot, 100> slots;
	std::map<UString, std::array<Groups, 4>> groups; // by organisation, per cluster set
	std::map<UString, std::vector<float>> danger;    // by organisation, per block
	std::map<UString, std::vector<int>> visits;      // by organisation, per block
	SquadCycle cycle;
	// Turn-based: organisations whose squads, and units, have decided this turn
	std::set<UString> turnDoneOrgs;
	std::set<UString> turnDoneUnits;
	size_t unitCycle = 0;
	size_t dangerCycle = 0;
	ItemPass itemPass;
	size_t psiCycle = 0;
	size_t teleportCycle = 0;
	// Block graph
	int blockCount = 0;
	std::vector<std::vector<std::pair<int, int>>> links; // per block: (block, link cost)
	std::vector<std::vector<int>> nearbyBlocks;          // per block: blocks within 16 tiles
	std::vector<Vec3<int>> blockCentre;
	Ticks graphBuilt = -1;

	void init(GameState &state);
	void tick(GameState &state);
	void buildGraph(GameState &state);

	// Knowledge
	bool controls(const StateRef<Organisation> &org) const;
	bool isThreat(const StateRef<Organisation> &org, const BattleUnit &u) const;
	bool active(const BattleUnit &u) const;
	int blockOf(GameState &state, const BattleUnit &u) const;
	int blockAt(GameState &state, Vec3<int> pos) const;
	Memory &memoryOf(const StateRef<Organisation> &org, const BattleUnit &u);
	bool knownAlive(const StateRef<Organisation> &org, const BattleUnit &u);
	void updateSightings(GameState &state);
	void updateNoise(GameState &state);
	void computeGroups(GameState &state, const StateRef<Organisation> &org, int set);
	void updateDanger(GameState &state, const StateRef<Organisation> &org);
	float dangerAt(const StateRef<Organisation> &org, int block) const;
	std::vector<int> flood(int from, int radius) const;
	RouteResult route(const StateRef<Organisation> &org, int from, int to, bool weighted) const;

	// Weapon tables (spec 7)
	static int armourClass(const BattleUnit &u, BodyPart part);
	static int targetClass(const BattleUnit &u);
	static std::array<StateRef<DamageType>, 2> weaponsOf(const BattleUnit &u);
	int tableEntry(GameState &state, int table, const StateRef<DamageType> &weapon, int armour,
	               int target) const;
	float weaponsAgainst(GameState &state, int table,
	                     const std::vector<std::array<StateRef<DamageType>, 2>> &weapons,
	                     const std::vector<sp<BattleUnit>> &victims) const;
	float meanWeaponRow(GameState &state, int table, const StateRef<DamageType> &weapon) const;

	// Squads
	std::vector<sp<BattleUnit>> squadMembers(GameState &state, const StateRef<Organisation> &org,
	                                         int squad);
	std::vector<sp<BattleUnit>> groupMembers(GameState &state, const StateRef<Organisation> &org,
	                                         int set, int group);
	std::vector<int> squadsOf(GameState &state, const StateRef<Organisation> &org);
	void mergeLoneUnits(GameState &state, const StateRef<Organisation> &org);
	void squadStep(GameState &state);
	bool evaluateSquadAction(GameState &state, const StateRef<Organisation> &org, int squad,
	                         int action, int group, Candidate &out);
	void considerCandidate(GameState &state, const Candidate &c);
	void finishSquad(GameState &state, const StateRef<Organisation> &org, int squad);
	bool giveUp(GameState &state, const StateRef<Organisation> &org, int squad, float best);
	void executeSquad(GameState &state, const StateRef<Organisation> &org, int squad,
	                  const Candidate &c, bool best);
	void squadSettings(GameState &state, const std::vector<sp<BattleUnit>> &members, int behaviour,
	                   int movement);
	void squadMove(GameState &state, const std::vector<sp<BattleUnit>> &members, Vec3<int> target,
	               int moveKind);
	int squadRow(GameState &state, const std::vector<sp<BattleUnit>> &members) const;

	// Units
	void unitStep(GameState &state);
	void fixedRoutine(GameState &state, BattleUnit &u, int group);
	bool unitInputs(GameState &state, BattleUnit &u, int group,
	                std::array<int, BRAIN_MAX_INPUTS> &inputs);
	int unitRow(GameState &state, BattleUnit &u, int group);
	void executeUnit(GameState &state, BattleUnit &u, int action, int group);
	int travelTime(const BattleUnit &u, Vec3<int> target) const;

	// Items (spec 8)
	bool itemUser(GameState &state, const BattleUnit &u) const;
	void itemStep(GameState &state);
	void valueItems(GameState &state, BattleUnit &u);
	bool valueItem(GameState &state, BattleUnit &u, ItemOption &o);
	void actOnItem(GameState &state, BattleUnit &u, const ItemOption &o);
	bool bestTarget(GameState &state, BattleUnit &u, const AEquipmentType &payload, int &value,
	                Vec3<int> &point);
	int blastValue(GameState &state, const BattleUnit &u, const AEquipmentType &payload,
	               Vec3<int> point);
	float payloadQuality(GameState &state, const AEquipmentType &payload) const;
	void resumeOrder(GameState &state, BattleUnit &u);
	// Start the pause after an order; move orders start it
	void startPause(BattleUnit &u);
	void moveUnit(GameState &state, BattleUnit &u, Vec3<int> target);

	// Psionics (spec 8)
	void psiStep(GameState &state);
	float psiOption(GameState &state, BattleUnit &u, const AEquipmentType &bender,
	                StateRef<BattleUnit> &target, PsiStatus &status);

	// Teleporters (the pre-release beta's routine)
	void teleportStep(GameState &state);

	// Learning
	int startExperience(const Candidate &c, int row, bool unitOrder);
	void endOrder(GameState &state, int slot);
	void checkDeadlines(GameState &state);
};

} // namespace OpenApoc
