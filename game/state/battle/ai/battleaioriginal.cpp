#include "game/state/battle/ai/battleaioriginal.h"
#include "framework/data.h"
#include "framework/filesystem.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "framework/options.h"
#include "game/state/battle/ai/unitaihelper.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleitem.h"
#include "game/state/battle/battleunit.h"
#include "game/state/battle/battleunitmission.h"
#include "game/state/city/building.h"
#include "game/state/gamestate.h"
#include "game/state/rules/aequipmenttype.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemapsector.h"
#include "game/state/rules/battle/damage.h"
#include "game/state/shared/aequipment.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_battleunit.h"
#include "library/strings_format.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <glm/glm.hpp>
#include <queue>
#include <sstream>

namespace OpenApoc
{

namespace
{
// Squads have at most 6 units (spec 4, "Squads")
constexpr int SQUAD_MAX = 6;
// Every order's deadline gets this on top of the travel time
constexpr int DEADLINE_EXTRA = 250;
// Route cost cap (spec 13)
constexpr float ROUTE_CAP = 250.0f;
// Danger weight in the danger-weighted route; the original's is a scenario value (0x2A1798)
// that is not identified yet
constexpr float DANGER_WEIGHT = 100.0f;
// A remembered enemy is forgotten when its uncertainty reaches this
constexpr int FORGET_RADIUS = 250;
// Blocks within this many tiles share danger
constexpr int NEARBY_TILES = 16;
// Ticks per danger pass for one organisation
constexpr int DANGER_PERIOD = 60;
// Ticks between rebuilds of the block graph (OpenApoc's blocks change with the map)
constexpr int GRAPH_PERIOD = 36 * 10;
// Ticks between noise checks, and how far noise is heard (tiles)
constexpr int NOISE_PERIOD = 9;
constexpr int NOISE_RANGE = 10;
// A unit seen is "currently seen" for this long
constexpr int SEEN_TICKS = 36;
// The original keeps the newest 10000 experiences
constexpr size_t EXPERIENCE_MAX = 10000;
// A squad member keeps this much teleporter charge in hand (the beta's teleporter routine)
constexpr int TELEPORT_RESERVE = 64;
// After a move or attack order a unit does not turn on its own for (behaviour + 1) x this many
// ticks, the pre-release beta's figure (the release adds 20, doc/battle-ai-beta-comparison.md)
constexpr int ORDER_PAUSE = 40;
// Squad stage list (spec 4): actions in order, then the final stage (0)
constexpr int STAGES[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 0};
constexpr int STAGE_COUNT = sizeof(STAGES) / sizeof(STAGES[0]);
// Weapon tables: armour classes x target classes
constexpr int ARMOUR_CLASSES = 26;
constexpr int TARGET_CLASSES = 15;
constexpr int TABLE_SIZE = ARMOUR_CLASSES * TARGET_CLASSES;
constexpr int TABLE_DEFAULT = 50;

const BodyPart BODY_PARTS[] = {BodyPart::Body, BodyPart::Legs, BodyPart::Helmet, BodyPart::LeftArm,
                               BodyPart::RightArm};

// The original's distance figure: 2 x max + mid + min of the absolute differences
int distanceFigure(Vec3<int> d)
{
	std::array<int, 3> a = {std::abs(d.x), std::abs(d.y), std::abs(d.z)};
	std::sort(a.begin(), a.end());
	return 2 * a[2] + a[1] + a[0];
}

bool isType(const BattleUnit &u, const char *id) { return u.agent->type.id == id; }
bool isBrainsucker(const BattleUnit &u) { return isType(u, "AGENTTYPE_BRAINSUCKER"); }
bool isFixedRoutineUnit(const BattleUnit &u)
{
	return isBrainsucker(u) || isType(u, "AGENTTYPE_HYPERWORM") || isType(u, "AGENTTYPE_POPPER");
}

int maxHealth(const BattleUnit &u) { return u.agent->current_stats.health; }
int health(const BattleUnit &u) { return std::max(0, u.agent->modified_stats.health); }
int speedOf(const BattleUnit &u) { return u.agent->modified_stats.getActualSpeedValue(); }

// Agent panel settings in the original's numbering (spec 5)
int behaviourSetting(const BattleUnit &u)
{
	switch (u.behavior_mode)
	{
		case BattleUnit::BehaviorMode::Evasive:
			return 0;
		case BattleUnit::BehaviorMode::Normal:
			return 1;
		case BattleUnit::BehaviorMode::Aggressive:
			return 2;
	}
	return 1;
}
void setBehaviour(BattleUnit &u, int b)
{
	u.setBehaviorMode(b <= 0   ? BattleUnit::BehaviorMode::Evasive
	                  : b == 1 ? BattleUnit::BehaviorMode::Normal
	                           : BattleUnit::BehaviorMode::Aggressive);
}
int movementSetting(const BattleUnit &u)
{
	switch (u.movement_mode)
	{
		case MovementMode::Prone:
			return 0;
		case MovementMode::Walking:
			return 1;
		case MovementMode::Running:
			return 2;
	}
	return 1;
}
void setMovement(BattleUnit &u, int m)
{
	u.setMovementMode(m <= 0   ? MovementMode::Prone
	                  : m == 1 ? MovementMode::Walking
	                           : MovementMode::Running);
}
// 0 no shot, 1 auto, 2 snap, 3 aimed
int fireSetting(const BattleUnit &u)
{
	if (u.fire_permission_mode == BattleUnit::FirePermissionMode::CeaseFire)
	{
		return 0;
	}
	switch (u.fire_aiming_mode)
	{
		case WeaponAimingMode::Auto:
			return 1;
		case WeaponAimingMode::Snap:
			return 2;
		case WeaponAimingMode::Aimed:
			return 3;
	}
	return 2;
}
void setFire(BattleUnit &u, int f)
{
	if (f <= 0)
	{
		u.setFirePermissionMode(BattleUnit::FirePermissionMode::CeaseFire);
		return;
	}
	u.setFirePermissionMode(BattleUnit::FirePermissionMode::AtWill);
	u.setWeaponAimingMode(f == 1   ? WeaponAimingMode::Auto
	                      : f == 2 ? WeaponAimingMode::Snap
	                               : WeaponAimingMode::Aimed);
}

// A stable small number for an id
int idClass(const UString &id, int count)
{
	unsigned sum = 0;
	for (auto c : id)
	{
		sum = sum * 31 + (unsigned char)c;
	}
	return (int)(sum % (unsigned)count);
}

Vec3<int> tileOf(const BattleUnit &u) { return (Vec3<int>)u.position; }

int clampInt(int64_t v) { return (int)std::clamp<int64_t>(v, -2000000000LL, 2000000000LL); }

// Mean of x^2 + y^2 + z^2 minus the squared mean, every mean truncated (spec 13)
int spreadOf(const std::vector<Vec3<int>> &points, const std::vector<int64_t> &extra = {})
{
	if (points.empty())
	{
		return 0;
	}
	const int64_t n = points.size();
	int64_t sx = 0, sy = 0, sz = 0, sq = 0;
	for (size_t i = 0; i < points.size(); i++)
	{
		auto &p = points[i];
		sx += p.x;
		sy += p.y;
		sz += p.z;
		sq += (int64_t)p.x * p.x + (int64_t)p.y * p.y + (int64_t)p.z * p.z;
		if (i < extra.size())
		{
			sq += extra[i];
		}
	}
	const int64_t cx = sx / n, cy = sy / n, cz = sz / n;
	return clampInt(sq / n - cx * cx - cy * cy - cz * cz);
}

Vec3<int> centreOf(const std::vector<Vec3<int>> &points)
{
	if (points.empty())
	{
		return {-1, -1, -1};
	}
	Vec3<int64_t> s = {0, 0, 0};
	for (auto &p : points)
	{
		s += Vec3<int64_t>{p.x, p.y, p.z};
	}
	const int64_t n = points.size();
	return {(int)(s.x / n), (int)(s.y / n), (int)(s.z / n)};
}

int roll(GameState &state) { return randBoundsInclusive(state.rng, 0, 999); }
} // namespace

BattleAIOriginal::BattleAIOriginal() = default;
BattleAIOriginal::~BattleAIOriginal() = default;

// ---------------------------------------------------------------------------------------------
// Learning data

namespace
{
constexpr const char *EXPERIENCE_FILE = "experiences.txt";
constexpr const char *WEAPON_FILE = "weapons.txt";

fs::path learningPath(const char *name)
{
	return fs::path(Options::battleAIDirOption.get()) / name;
}
} // namespace

void BattleAIOriginal::loadLearningData(GameState &state)
{
	state.battleAIExperience.clear();
	state.battleAIModelRebuilt = false;
	state.battleAIWeaponTableAttacker.clear();
	state.battleAIWeaponTableVictim.clear();
	// Experiences learned in earlier battles, of this or any other game
	std::ifstream experiences(learningPath(EXPERIENCE_FILE));
	if (experiences)
	{
		std::ostringstream text;
		text << experiences.rdbuf();
		state.battleAIExperience = text.str();
	}
	if (!readExperiences(state).empty())
	{
		state.battleAIModelRebuilt = true;
	}
	else
	{
		// None yet: the factory experiences
		state.battleAIExperience.clear();
		auto file = fw().data->fs.open("xcom3/tacdata/exper0.dat");
		if (file)
		{
			auto size = file.size();
			auto data = file.readAll();
			writeExperiences(state, BrainModel::parseExperienceFile(
			                            std::vector<uint8_t>(data.get(), data.get() + size)));
		}
		else
		{
			LogWarning("Battle AI: no EXPER0.DAT, starting without experience");
		}
	}
	// Weapon tables: lines "attacker|victim <damage type> <entries...>"
	std::ifstream weapons(learningPath(WEAPON_FILE));
	std::string line;
	while (std::getline(weapons, line))
	{
		std::istringstream in(line);
		std::string table, damageType;
		if (!(in >> table >> damageType) || (table != "attacker" && table != "victim"))
		{
			continue;
		}
		std::vector<int> row;
		int v;
		while (in >> v)
		{
			row.push_back(std::clamp(v, 0, 255));
		}
		if (row.size() != (size_t)TABLE_SIZE)
		{
			continue;
		}
		(table == "attacker" ? state.battleAIWeaponTableAttacker
		                     : state.battleAIWeaponTableVictim)[damageType] = row;
	}
}

void BattleAIOriginal::saveLearningData(const GameState &state, bool experiences)
{
	try
	{
		fs::path dir = Options::battleAIDirOption.get();
		if (!fs::exists(dir) && !fs::create_directories(dir))
		{
			LogWarning("Battle AI: could not create \"{0}\"", dir.string());
			return;
		}
		if (experiences)
		{
			std::ofstream out(learningPath(EXPERIENCE_FILE));
			out << state.battleAIExperience;
			if (!out)
			{
				LogWarning("Battle AI: could not write {0}", EXPERIENCE_FILE);
			}
		}
		std::ofstream out(learningPath(WEAPON_FILE));
		for (auto *tables : {&state.battleAIWeaponTableAttacker, &state.battleAIWeaponTableVictim})
		{
			for (auto &row : *tables)
			{
				out << (tables == &state.battleAIWeaponTableAttacker ? "attacker " : "victim ")
				    << row.first;
				for (auto v : row.second)
				{
					out << ' ' << v;
				}
				out << '\n';
			}
		}
		if (!out)
		{
			LogWarning("Battle AI: could not write {0}", WEAPON_FILE);
		}
	}
	catch (const fs::filesystem_error &e)
	{
		LogWarning("Battle AI: could not write its learning files: {0}", e.what());
	}
}

std::vector<BrainExperience> BattleAIOriginal::readExperiences(const GameState &state)
{
	std::vector<BrainExperience> out;
	std::istringstream in(state.battleAIExperience);
	std::string record;
	while (std::getline(in, record, ';'))
	{
		std::istringstream r(record);
		BrainExperience e;
		// Skip damaged records (the file can be edited or shared by players)
		if (!(r >> e.net >> e.inputCount >> e.outcomeClass) || e.outcomeClass < 0 ||
		    e.outcomeClass >= BRAIN_MAX_CLASSES)
		{
			continue;
		}
		e.inputCount = std::clamp(e.inputCount, 0, BRAIN_MAX_INPUTS);
		for (int i = 0; i < e.inputCount; i++)
		{
			r >> e.inputs[i];
		}
		out.push_back(e);
	}
	return out;
}

void BattleAIOriginal::writeExperiences(GameState &state,
                                        const std::vector<BrainExperience> &records)
{
	std::ostringstream out;
	for (auto &e : records)
	{
		out << e.net << ' ' << e.inputCount << ' ' << e.outcomeClass;
		for (int i = 0; i < e.inputCount; i++)
		{
			out << ' ' << e.inputs[i];
		}
		out << ";\n";
	}
	state.battleAIExperience = out.str();
}

// ---------------------------------------------------------------------------------------------
// Set-up and the tick

void BattleAIOriginal::init(GameState &state)
{
	initialised = true;
	auto &battle = *state.current_battle;
	for (auto &o : battle.participants)
	{
		if (o == state.getPlayer() || (battle.hotseat && o != state.getCivilian()))
		{
			continue;
		}
		orgs.push_back(o);
	}
	loadLearningData(state);
	bool loaded = false;
	if (!state.battleAIModelRebuilt)
	{
		auto file = fw().data->fs.open("xcom3/tacdata/brain0.dat");
		if (file)
		{
			auto size = file.size();
			auto data = file.readAll();
			loaded = model.loadBrainFile(std::vector<uint8_t>(data.get(), data.get() + size));
		}
	}
	if (!loaded)
	{
		model.rebuild(readExperiences(state));
	}
	for (auto &u : battle.units)
	{
		units[u.first].startPosition = tileOf(*u.second);
	}
	buildGraph(state);
}

void BattleAIOriginal::update(GameState &state, unsigned int ticks)
{
	if (!state.current_battle)
	{
		return;
	}
	if (!initialised)
	{
		init(state);
	}
	ticksAccumulated += ticks;
	while (ticksAccumulated >= OG_TICK)
	{
		ticksAccumulated -= OG_TICK;
		now++;
		tick(state);
	}
}

void BattleAIOriginal::tick(GameState &state)
{
	auto &battle = *state.current_battle;
	if (orgs.empty())
	{
		return;
	}
	if (now - graphBuilt >= GRAPH_PERIOD)
	{
		buildGraph(state);
	}
	updateSightings(state);
	if (now % NOISE_PERIOD == 0)
	{
		updateNoise(state);
	}
	if (now % DANGER_PERIOD == 0)
	{
		dangerCycle = (dangerCycle + 1) % orgs.size();
		updateDanger(state, orgs[dangerCycle]);
	}
	checkDeadlines(state);
	if (battle.mode == Battle::Mode::TurnBased)
	{
		bool ours = false;
		for (auto &o : orgs)
		{
			ours = ours || o == battle.currentActiveOrganisation;
		}
		if (!ours || !battle.interruptUnits.empty() || !battle.interruptQueue.empty())
		{
			return;
		}
	}
	squadStep(state);
	unitStep(state);
	itemStep(state);
	psiStep(state);
	teleportStep(state);
}

void BattleAIOriginal::beginTurn(GameState &state, StateRef<Organisation> org)
{
	// Turn-based: one decision round per squad and unit each turn. Missions were cancelled at
	// the turn's start; carry on with running orders
	turnDoneOrgs.erase(org.id);
	for (auto &u : state.current_battle->units)
	{
		if (u.second->owner == org)
		{
			turnDoneUnits.erase(u.first);
		}
	}
	for (auto &u : state.current_battle->units)
	{
		if (u.second->owner != org || !active(*u.second))
		{
			continue;
		}
		auto &d = units[u.first];
		auto &o = d.unitOrder.action != 0 ? d.unitOrder : d.squadOrder;
		if (o.action != 0 && o.hasTarget && tileOf(*u.second) != o.target)
		{
			moveUnit(state, *u.second, o.target);
		}
	}
}

void BattleAIOriginal::buildGraph(GameState &state)
{
	auto &battle = *state.current_battle;
	graphBuilt = now;
	const int n = (int)battle.losBlocks.size();
	const bool sizeChanged = n != blockCount;
	blockCount = n;
	links.assign(n, {});
	blockCentre.resize(n);
	for (int i = 0; i < n; i++)
	{
		auto &lb = *battle.losBlocks[i];
		blockCentre[i] = (lb.start + lb.end) / 2;
	}
	auto &cost = battle.linkCost[BattleUnitType::SmallWalker];
	auto &flyCost = battle.linkCost[BattleUnitType::SmallFlyer];
	for (int i = 0; i < n; i++)
	{
		for (int j = i + 1; j < n; j++)
		{
			int c = cost.size() > (size_t)(i + j * n) ? cost[i + j * n] : -1;
			if (c < 0)
			{
				c = flyCost.size() > (size_t)(i + j * n) ? flyCost[i + j * n] : -1;
			}
			if (c < 0)
			{
				continue;
			}
			// OpenApoc's path cost is about 4 per tile, the original's distance figure 2
			c = std::max(1, c / 2);
			links[i].emplace_back(j, c);
			links[j].emplace_back(i, c);
		}
	}
	if (sizeChanged)
	{
		nearbyBlocks.assign(n, {});
		for (int i = 0; i < n; i++)
		{
			for (int j = 0; j < n; j++)
			{
				auto d = blockCentre[i] - blockCentre[j];
				if (j != i && std::abs(d.z) <= 1 &&
				    d.x * d.x + d.y * d.y <= NEARBY_TILES * NEARBY_TILES)
				{
					nearbyBlocks[i].push_back(j);
				}
			}
		}
		for (auto &o : orgs)
		{
			danger[o.id].assign(n, 0.0f);
			visits[o.id].assign(n, 0);
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Knowledge (spec 7)

bool BattleAIOriginal::controls(const StateRef<Organisation> &org) const
{
	return std::find(orgs.begin(), orgs.end(), org) != orgs.end();
}

bool BattleAIOriginal::isThreat(const StateRef<Organisation> &org, const BattleUnit &u) const
{
	if (u.owner == org)
	{
		return false;
	}
	// Civilians treat every non-civilian as a threat
	if (org->id == "ORG_CIVILIAN")
	{
		return true;
	}
	return org->isRelatedTo(u.owner) == Organisation::Relation::Hostile;
}

bool BattleAIOriginal::active(const BattleUnit &u) const
{
	return !u.isDead() && !u.retreated && !u.destroyed && u.isConscious() && u.tileObject;
}

int BattleAIOriginal::blockAt(GameState &state, Vec3<int> pos) const
{
	auto &battle = *state.current_battle;
	if (pos.x < 0 || pos.y < 0 || pos.z < 0 || pos.x >= battle.size.x || pos.y >= battle.size.y ||
	    pos.z >= battle.size.z)
	{
		return -1;
	}
	const int b = battle.getLosBlockID(pos.x, pos.y, pos.z);
	return b < blockCount ? b : -1;
}

int BattleAIOriginal::blockOf(GameState &state, const BattleUnit &u) const
{
	return blockAt(state, tileOf(u));
}

BattleAIOriginal::Memory &BattleAIOriginal::memoryOf(const StateRef<Organisation> &org,
                                                     const BattleUnit &u)
{
	return units[u.id].memory[org.id];
}

bool BattleAIOriginal::knownAlive(const StateRef<Organisation> &org, const BattleUnit &u)
{
	auto &m = memoryOf(org, u);
	return m.lastSeen >= 0 && maxHealth(u) > m.damage;
}

std::array<StateRef<DamageType>, 2> BattleAIOriginal::weaponsOf(const BattleUnit &u)
{
	std::array<StateRef<DamageType>, 2> out;
	const sp<AEquipment> hands[] = {u.agent->rightHandItem, u.agent->leftHandItem};
	for (int i = 0; i < 2; i++)
	{
		auto &e = hands[i];
		if (!e || e->type->type != AEquipmentType::Type::Weapon)
		{
			continue;
		}
		auto payload = e->getPayloadType();
		if (payload)
		{
			out[i] = payload->damage_type;
		}
	}
	return out;
}

void BattleAIOriginal::updateSightings(GameState &state)
{
	auto &battle = *state.current_battle;
	for (auto &org : orgs)
	{
		auto it = battle.visibleUnits.find(org);
		if (it == battle.visibleUnits.end())
		{
			continue;
		}
		for (auto &seen : it->second)
		{
			if (seen->owner == org || !active(*seen))
			{
				continue;
			}
			auto &m = memoryOf(org, *seen);
			if (blockOf(state, *seen) < 0)
			{
				continue;
			}
			m.lastSeen = now;
			m.seenUntil = now + SEEN_TICKS;
			m.block = blockOf(state, *seen);
			m.movement = seen->isMoving() ? speedOf(*seen) : 0;
			m.weapons = weaponsOf(*seen);
			m.damage = maxHealth(*seen) - health(*seen);
		}
	}
	// Seeing an enemy puts a unit under individual control
	for (auto &u : battle.units)
	{
		if (controls(u.second->owner) && active(*u.second) && !u.second->visibleEnemies.empty())
		{
			units[u.first].individual = true;
		}
	}
}

void BattleAIOriginal::updateNoise(GameState &state)
{
	auto &battle = *state.current_battle;
	for (auto &s : battle.units)
	{
		auto &source = *s.second;
		if (!active(source) || (!source.isMoving() && !source.isAttacking()))
		{
			continue;
		}
		const int sourceBlock = blockOf(state, source);
		for (auto &org : orgs)
		{
			if (!isThreat(org, source))
			{
				continue;
			}
			auto &m = memoryOf(org, source);
			if (m.seenUntil >= now)
			{
				continue;
			}
			for (auto &l : battle.units)
			{
				auto &listener = *l.second;
				if (listener.owner != org || !active(listener) ||
				    glm::distance(listener.position, source.position) >= NOISE_RANGE)
				{
					continue;
				}
				const int lb = blockOf(state, listener);
				bool near = lb == sourceBlock;
				if (!near && lb >= 0)
				{
					for (auto &link : links[lb])
					{
						near = near || link.first == sourceBlock;
					}
				}
				if (!near)
				{
					continue;
				}
				if (sourceBlock < 0)
				{
					break;
				}
				m.lastSeen = now;
				m.block = sourceBlock;
				m.damage = 0;
				if (source.isAttacking())
				{
					m.weapons = weaponsOf(source);
				}
				break;
			}
		}
	}
}

void BattleAIOriginal::computeGroups(GameState &state, const StateRef<Organisation> &org, int set)
{
	auto &battle = *state.current_battle;
	class Entry
	{
	  public:
		Vec3<float> pos;
		double r2;
		bool alive = true;
	};
	std::vector<Entry> entries;
	std::vector<sp<BattleUnit>> enemies;
	for (auto &u : battle.units)
	{
		auto &v = *u.second;
		if (v.isDead() || v.retreated || v.destroyed || !isThreat(org, v) || !knownAlive(org, v))
		{
			continue;
		}
		auto &m = memoryOf(org, v);
		if (m.block < 0 || m.block >= blockCount)
		{
			continue;
		}
		const double r = (double)(((int64_t)m.movement * (now - m.lastSeen) / 10) / 4) / 2;
		entries.push_back({(Vec3<float>)blockCentre[m.block], r * r});
		enemies.push_back(u.second);
	}
	// Merge the closest pair while it is close enough for its uncertainty
	while (true)
	{
		int bi = -1, bj = -1;
		double bd = 0;
		for (size_t i = 0; i < entries.size(); i++)
		{
			for (size_t j = i + 1; j < entries.size(); j++)
			{
				if (!entries[i].alive || !entries[j].alive ||
				    std::fabs(entries[i].pos.z - entries[j].pos.z) > 1.5f)
				{
					continue;
				}
				auto d = entries[i].pos - entries[j].pos;
				const double dist = glm::dot(d, d) + (entries[i].r2 + entries[j].r2) / 2;
				if (bi < 0 || dist < bd)
				{
					bi = (int)i;
					bj = (int)j;
					bd = dist;
				}
			}
		}
		if (bi < 0 || bd > 100)
		{
			break;
		}
		entries[bi].pos = (entries[bi].pos + entries[bj].pos) / 2.0f;
		entries[bi].r2 = bd;
		entries[bj].alive = false;
	}
	std::vector<Vec3<float>> clusters;
	for (auto &e : entries)
	{
		if (e.alive)
		{
			clusters.push_back(e.pos);
		}
	}
	// Every enemy joins the nearest cluster by where it really is; numbered by appearance
	auto &g = groups[org.id][set];
	g.centres.clear();
	g.groupOf.clear();
	std::map<int, int> number;
	std::vector<std::vector<Vec3<int>>> positions;
	for (auto &v : enemies)
	{
		int nearest = -1;
		float nd = 0;
		for (size_t c = 0; c < clusters.size(); c++)
		{
			auto d = clusters[c] - v->position;
			const float dd = glm::dot(d, d);
			if (nearest < 0 || dd < nd)
			{
				nearest = (int)c;
				nd = dd;
			}
		}
		if (nearest < 0)
		{
			continue;
		}
		if (number.find(nearest) == number.end())
		{
			number[nearest] = (int)positions.size();
			positions.push_back({});
		}
		const int id = number[nearest];
		g.groupOf[v->id] = id;
		positions[id].push_back(blockCentre[memoryOf(org, *v).block]);
	}
	for (auto &p : positions)
	{
		g.centres.push_back((Vec3<float>)centreOf(p));
	}
}

std::vector<int> BattleAIOriginal::flood(int from, int radius) const
{
	std::vector<int> out;
	if (from < 0 || from >= blockCount)
	{
		return out;
	}
	std::vector<int> dist(blockCount, INT32_MAX);
	using Item = std::pair<int, int>;
	std::priority_queue<Item, std::vector<Item>, std::greater<Item>> queue;
	dist[from] = 0;
	queue.emplace(0, from);
	while (!queue.empty())
	{
		auto [d, b] = queue.top();
		queue.pop();
		if (d != dist[b])
		{
			continue;
		}
		out.push_back(b);
		for (auto &l : links[b])
		{
			const int nd = d + l.second;
			if (nd <= radius && nd < dist[l.first])
			{
				dist[l.first] = nd;
				queue.emplace(nd, l.first);
			}
		}
	}
	return out;
}

void BattleAIOriginal::updateDanger(GameState &state, const StateRef<Organisation> &org)
{
	auto &battle = *state.current_battle;
	std::vector<float> acc(blockCount, 0.0f);
	std::vector<sp<BattleUnit>> ours;
	for (auto &u : battle.units)
	{
		if (u.second->owner == org && active(*u.second))
		{
			ours.push_back(u.second);
		}
	}
	for (auto &u : battle.units)
	{
		auto &v = *u.second;
		if (v.isDead() || v.retreated || v.destroyed)
		{
			continue;
		}
		std::vector<int> covered;
		float value = 0.0f;
		if (v.owner == org)
		{
			if (!active(v))
			{
				continue;
			}
			// Own units make their area safer
			float sum = 0.0f;
			int count = 0;
			for (auto &w : weaponsOf(v))
			{
				if (w)
				{
					sum += meanWeaponRow(state, 2, w);
					count++;
				}
			}
			value = count ? -sum / count : 0.0f;
			covered = {blockOf(state, v)};
		}
		else if (isThreat(org, v))
		{
			auto &m = memoryOf(org, v);
			if (m.lastSeen < 0 || maxHealth(v) <= m.damage)
			{
				continue;
			}
			const int64_t radius = (int64_t)std::max(3, m.movement) * (now - m.lastSeen) / 10;
			if (radius >= FORGET_RADIUS)
			{
				m.lastSeen = -1;
				continue;
			}
			// The flood starts where the enemy really is, as in the original
			covered = flood(blockOf(state, v), (int)radius);
			std::vector<std::array<StateRef<DamageType>, 2>> w = {m.weapons};
			const int known = (m.weapons[0] ? 1 : 0) + (m.weapons[1] ? 1 : 0);
			value = 16.0f * (known && !ours.empty() ? weaponsAgainst(state, 1, w, ours) /
			                                              (known * std::size(BODY_PARTS))
			                                        : (float)TABLE_DEFAULT);
		}
		else
		{
			continue;
		}
		if (covered.empty() || covered[0] < 0)
		{
			continue;
		}
		std::set<int> all(covered.begin(), covered.end());
		for (auto b : covered)
		{
			all.insert(nearbyBlocks[b].begin(), nearbyBlocks[b].end());
		}
		const float share = value / all.size();
		for (auto b : all)
		{
			acc[b] += share;
		}
	}
	danger[org.id] = acc;
}

float BattleAIOriginal::dangerAt(const StateRef<Organisation> &org, int block) const
{
	auto it = danger.find(org.id);
	if (it == danger.end() || block < 0 || block >= (int)it->second.size())
	{
		return 0.0f;
	}
	return it->second[block];
}

BattleAIOriginal::RouteResult BattleAIOriginal::route(const StateRef<Organisation> &org, int from,
                                                      int to, bool weighted) const
{
	RouteResult result;
	if (from < 0 || to < 0 || from >= blockCount || to >= blockCount)
	{
		return result;
	}
	std::vector<float> cost(blockCount, ROUTE_CAP);
	std::vector<int> previous(blockCount, -1);
	std::vector<int> previousLink(blockCount, 0);
	using Item = std::pair<float, int>;
	std::priority_queue<Item, std::vector<Item>, std::greater<Item>> queue;
	cost[from] = 0;
	queue.emplace(0.0f, from);
	while (!queue.empty())
	{
		auto [c, b] = queue.top();
		queue.pop();
		if (c != cost[b])
		{
			continue;
		}
		if (b == to)
		{
			break;
		}
		const float factor = weighted ? std::max(0.0f, dangerAt(org, b)) / DANGER_WEIGHT + 1 : 1;
		for (auto &l : links[b])
		{
			const float nc = c + std::max(0.0f, l.second / 4.0f * factor);
			if (nc < cost[l.first])
			{
				cost[l.first] = nc;
				previous[l.first] = b;
				previousLink[l.first] = l.second;
				queue.emplace(nc, l.first);
			}
		}
	}
	int end = to;
	result.reached = 2;
	if (cost[to] >= ROUTE_CAP)
	{
		// Not reached: the reached block nearest the target
		result.reached = 1;
		int best = INT32_MAX;
		for (int b = 0; b < blockCount; b++)
		{
			if (cost[b] < ROUTE_CAP)
			{
				auto d = blockCentre[b] - blockCentre[to];
				const int dd = d.x * d.x + d.y * d.y + d.z * d.z;
				if (dd < best)
				{
					best = dd;
					end = b;
				}
			}
		}
	}
	for (int b = end; b != -1; b = previous[b])
	{
		result.path.insert(result.path.begin(), b);
		if (previous[b] != -1)
		{
			result.sumCost += previousLink[b];
			result.sumCostDanger +=
			    clampInt((int64_t)previousLink[b] *
			             (int64_t)(dangerAt(org, b) + dangerAt(org, previous[b])));
		}
	}
	return result;
}

// ---------------------------------------------------------------------------------------------
// Weapon tables (spec 7)

int BattleAIOriginal::armourClass(const BattleUnit &u, BodyPart part)
{
	auto armour = u.agent->getArmor(part);
	if (armour)
	{
		return 1 + std::clamp(armour->armor / 10, 0, 14);
	}
	auto it = u.agent->type->armor.find(part);
	if (it != u.agent->type->armor.end() && it->second > 0)
	{
		return 16 + std::clamp(it->second / 10, 0, 4);
	}
	return 0;
}

int BattleAIOriginal::targetClass(const BattleUnit &u)
{
	auto &modifier = u.agent->type->damage_modifier;
	return modifier ? idClass(modifier.id, TARGET_CLASSES) : 0;
}

int BattleAIOriginal::tableEntry(GameState &state, int table, const StateRef<DamageType> &weapon,
                                 int armour, int target) const
{
	if (!weapon)
	{
		return TABLE_DEFAULT;
	}
	auto &tables = table == 1 ? state.battleAIWeaponTableAttacker : state.battleAIWeaponTableVictim;
	auto it = tables.find(weapon.id);
	if (it == tables.end() || it->second.size() != (size_t)TABLE_SIZE)
	{
		return TABLE_DEFAULT;
	}
	return it->second[armour * TARGET_CLASSES + target];
}

float BattleAIOriginal::meanWeaponRow(GameState &state, int table,
                                      const StateRef<DamageType> &weapon) const
{
	auto &tables = table == 1 ? state.battleAIWeaponTableAttacker : state.battleAIWeaponTableVictim;
	auto it = tables.find(weapon.id);
	if (it == tables.end() || it->second.empty())
	{
		return TABLE_DEFAULT;
	}
	float sum = 0;
	for (auto v : it->second)
	{
		sum += v;
	}
	return sum / it->second.size();
}

float BattleAIOriginal::weaponsAgainst(
    GameState &state, int table, const std::vector<std::array<StateRef<DamageType>, 2>> &weapons,
    const std::vector<sp<BattleUnit>> &victims) const
{
	if (weapons.empty() || victims.empty())
	{
		return 0.0f;
	}
	float sum = 0.0f;
	for (auto &pair : weapons)
	{
		for (auto &w : pair)
		{
			if (!w)
			{
				continue;
			}
			for (auto &v : victims)
			{
				const int target = targetClass(*v);
				for (auto part : BODY_PARTS)
				{
					sum += tableEntry(state, table, w, armourClass(*v, part), target);
				}
			}
		}
	}
	return sum / (weapons.size() * victims.size());
}

void BattleAIOriginal::unitHit(GameState &state, BattleUnit &victim, StateRef<BattleUnit> attacker,
                               StateRef<DamageType> damageType, BodyPart part, int damage,
                               int nominalDamage)
{
	if (!initialised || damage <= 0)
	{
		return;
	}
	auto &v = units[victim.id];
	v.hitsTaken = std::min(255, v.hitsTaken + 1);
	if (controls(victim.owner))
	{
		v.individual = true;
	}
	for (auto slot : {v.squadOrder.slot, v.unitOrder.slot})
	{
		if (slot >= 0 && slots[slot].state == 1)
		{
			slots[slot].taken += damage;
		}
	}
	if (attacker)
	{
		auto &a = units[attacker->id];
		a.hitsMade = std::min(255, a.hitsMade + 1);
		for (auto slot : {a.squadOrder.slot, a.unitOrder.slot})
		{
			if (slot >= 0 && slots[slot].state == 1)
			{
				slots[slot].dealt += damage;
			}
		}
	}
	// Running average of damage done against nominal damage, per weapon, armour and target
	if (damageType && nominalDamage > 0)
	{
		const int index = armourClass(victim, part) * TARGET_CLASSES + targetClass(victim);
		for (auto *tables : {&state.battleAIWeaponTableAttacker, &state.battleAIWeaponTableVictim})
		{
			auto &row = (*tables)[damageType.id];
			if (row.size() != (size_t)TABLE_SIZE)
			{
				row.assign(TABLE_SIZE, TABLE_DEFAULT);
			}
			row[index] =
			    std::clamp((9 * row[index] + 4 * (60 * damage / nominalDamage)) / 10, 0, 255);
		}
	}
}

void BattleAIOriginal::unitDown(GameState &state, BattleUnit &victim, StateRef<BattleUnit> attacker,
                                bool dead)
{
	if (!initialised)
	{
		return;
	}
	if (attacker)
	{
		auto &a = units[attacker->id];
		if (a.squadOrder.slot >= 0 && slots[a.squadOrder.slot].state == 1)
		{
			slots[a.squadOrder.slot].dealt += maxHealth(victim);
		}
	}
	// Organisations that see the body know the unit is dead
	if (dead && victim.tileObject)
	{
		auto pos = tileOf(victim);
		for (auto &org : orgs)
		{
			auto it = state.current_battle->visibleTiles.find(org);
			if (it != state.current_battle->visibleTiles.end() &&
			    state.current_battle->getVisible(org, pos.x, pos.y, pos.z))
			{
				memoryOf(org, victim).damage = maxHealth(victim);
			}
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Squads (spec 4)

std::vector<sp<BattleUnit>>
BattleAIOriginal::squadMembers(GameState &state, const StateRef<Organisation> &org, int squad)
{
	std::vector<sp<BattleUnit>> out;
	for (auto &u : state.current_battle->units)
	{
		if (u.second->owner == org && u.second->squadNumber == squad && active(*u.second) &&
		    u.second->moraleState == MoraleState::Normal)
		{
			out.push_back(u.second);
		}
	}
	return out;
}

std::vector<sp<BattleUnit>> BattleAIOriginal::groupMembers(GameState &state,
                                                           const StateRef<Organisation> &org,
                                                           int set, int group)
{
	std::vector<sp<BattleUnit>> out;
	auto &g = groups[org.id][set];
	for (auto &u : state.current_battle->units)
	{
		auto it = g.groupOf.find(u.first);
		if (it == g.groupOf.end() || it->second != group || u.second->isDead() ||
		    !knownAlive(org, *u.second))
		{
			continue;
		}
		// Memory may have moved since the groups were made; skip units with no known block
		const int block = memoryOf(org, *u.second).block;
		if (block >= 0 && block < blockCount)
		{
			out.push_back(u.second);
		}
	}
	return out;
}

std::vector<int> BattleAIOriginal::squadsOf(GameState &state, const StateRef<Organisation> &org)
{
	std::set<int> squads;
	for (auto &u : state.current_battle->units)
	{
		if (u.second->owner == org && active(*u.second) && u.second->squadNumber >= 0)
		{
			squads.insert(u.second->squadNumber);
		}
	}
	return std::vector<int>(squads.begin(), squads.end());
}

void BattleAIOriginal::mergeLoneUnits(GameState &state, const StateRef<Organisation> &org)
{
	auto &battle = *state.current_battle;
	for (auto &u : battle.units)
	{
		auto &unit = *u.second;
		if (unit.owner != org || !active(unit) || units[u.first].individual)
		{
			continue;
		}
		if (unit.squadNumber >= 0 && squadMembers(state, org, unit.squadNumber).size() > 1)
		{
			continue;
		}
		int bestSquad = -1;
		float bestDistance = 0;
		for (auto squad : squadsOf(state, org))
		{
			if (squad == unit.squadNumber)
			{
				continue;
			}
			auto members = squadMembers(state, org, squad);
			if (members.empty() || members.size() >= SQUAD_MAX)
			{
				continue;
			}
			const float d = glm::distance(members.front()->position, unit.position);
			if (bestSquad < 0 || d < bestDistance)
			{
				bestSquad = squad;
				bestDistance = d;
			}
		}
		if (bestSquad >= 0)
		{
			unit.assignToSquad(battle, bestSquad);
		}
	}
}

int BattleAIOriginal::squadRow(GameState &, const std::vector<sp<BattleUnit>> &members) const
{
	for (auto &m : members)
	{
		if (isBrainsucker(*m))
		{
			return 1;
		}
	}
	return 0;
}

void BattleAIOriginal::squadStep(GameState &state)
{
	auto &battle = *state.current_battle;
	if (cycle.orgIndex >= orgs.size())
	{
		cycle.orgIndex = 0;
	}
	auto org = orgs[cycle.orgIndex];
	if (battle.mode == Battle::Mode::TurnBased &&
	    (org != battle.currentActiveOrganisation || turnDoneOrgs.count(org.id)))
	{
		cycle.orgIndex++;
		cycle.started = false;
		return;
	}
	if (!cycle.started)
	{
		// Before an organisation's turn: lone units join squads; visit counters go up
		mergeLoneUnits(state, org);
		auto &v = visits[org.id];
		v.resize(blockCount, 0);
		for (auto &u : battle.units)
		{
			const int b =
			    u.second->owner == org && active(*u.second) ? blockOf(state, *u.second) : -1;
			if (b >= 0)
			{
				v[b]++;
			}
		}
		cycle.started = true;
		cycle.squadIndex = 0;
		cycle.stage = 0;
		cycle.group = 0;
		cycle.best = {};
		cycle.drawn = {};
		cycle.total = 0;
	}
	auto squads = squadsOf(state, org);
	if (cycle.squadIndex >= squads.size())
	{
		if (battle.mode == Battle::Mode::TurnBased)
		{
			turnDoneOrgs.insert(org.id);
		}
		cycle.orgIndex++;
		cycle.started = false;
		return;
	}
	const int squad = squads[cycle.squadIndex];
	const int action = STAGES[cycle.stage];
	if (action == 0)
	{
		finishSquad(state, org, squad);
		cycle.squadIndex++;
		cycle.stage = 0;
		cycle.group = 0;
		cycle.best = {};
		cycle.drawn = {};
		cycle.total = 0;
		return;
	}
	const bool perGroup = (action >= 2 && action <= 7) || action == 9 || action == 10;
	if (!perGroup)
	{
		Candidate c;
		if (evaluateSquadAction(state, org, squad, action, -1, c))
		{
			considerCandidate(state, c);
		}
		cycle.stage = std::min(cycle.stage + 1, STAGE_COUNT - 1);
		return;
	}
	if (action == 2 && cycle.group == 0)
	{
		computeGroups(state, org, 1);
	}
	const int groupCount = (int)groups[org.id][1].centres.size();
	// Civilians do not take actions against enemy groups
	if (org == state.getCivilian() || cycle.group >= groupCount)
	{
		cycle.stage++;
		cycle.group = 0;
		return;
	}
	Candidate c;
	if (evaluateSquadAction(state, org, squad, action, cycle.group, c))
	{
		considerCandidate(state, c);
	}
	cycle.group++;
	if (cycle.group >= groupCount)
	{
		cycle.stage++;
		cycle.group = 0;
	}
}

void BattleAIOriginal::considerCandidate(GameState &state, const Candidate &c)
{
	if (cycle.best.action == 0 || c.value > cycle.best.value)
	{
		cycle.best = c;
	}
	// Running weighted draw: each candidate ends up drawn with probability value / total
	cycle.total += c.value;
	if (c.value > 0 && roll(state) < c.value * 1000.0f / cycle.total)
	{
		cycle.drawn = c;
	}
}

bool BattleAIOriginal::evaluateSquadAction(GameState &state, const StateRef<Organisation> &org,
                                           int squad, int action, int group, Candidate &out)
{
	auto members = squadMembers(state, org, squad);
	if (members.empty())
	{
		return false;
	}
	out = {};
	out.action = action;
	out.group = group;
	auto &in = out.inputs;

	// Squad block (inputs 0..6) and the squad's shape
	const int n = (int)members.size();
	int suckers = 0, sumMax = 0, sumHealth = 0, sumSpeed = 0, sumMade = 0, sumTaken = 0;
	std::vector<Vec3<int>> positions;
	for (auto &m : members)
	{
		auto &d = units[m->id];
		suckers += isBrainsucker(*m) ? 1 : 0;
		sumMax += maxHealth(*m);
		sumHealth += health(*m);
		sumSpeed += speedOf(*m);
		sumMade += d.hitsMade;
		sumTaken += d.hitsTaken;
		positions.push_back(tileOf(*m));
	}
	if (sumSpeed == 0)
	{
		return false;
	}
	const Vec3<int> centre = centreOf(positions);
	int centreBlock = blockAt(state, centre);
	if (centreBlock < 0)
	{
		centreBlock = blockOf(state, *members.front());
	}
	if (centreBlock < 0)
	{
		return false;
	}
	const int spread = spreadOf(positions);
	in[0] = n;
	in[1] = suckers;
	in[2] = sumMax / n;
	in[3] = sumHealth / n;

	if (action == 11)
	{
		in[4] = sumMade * 10 / n;
		in[5] = sumTaken * 10 / n;
		float d = 0;
		for (auto &m : members)
		{
			d += dangerAt(org, blockOf(state, *m));
		}
		in[6] = (int)(d / n);
		in[7] = spread;
		in[8] = (int)dangerAt(org, centreBlock);
		out.inputCount = 9;
		// Regroup at the centre block when the slowest member is not in it
		int slowest = -1, slowestTime = -1;
		for (int i = 0; i < n; i++)
		{
			const int t = travelTime(*members[i], blockCentre[centreBlock]);
			if (t > slowestTime)
			{
				slowestTime = t;
				slowest = i;
			}
		}
		if (slowest >= 0 && blockOf(state, *members[slowest]) != centreBlock)
		{
			auto r = route(org, blockOf(state, *members[slowest]), centreBlock, true);
			if (r.reached != 2)
			{
				return false;
			}
			out.hasTarget = true;
			out.target = blockCentre[centreBlock];
		}
	}
	else
	{
		in[4] = sumSpeed / n;
		in[5] = sumMade * 10 / n;
		in[6] = sumTaken * 10 / n;
		in[7] = spread;
	}

	if (action == 1)
	{
		// Explore: the least visited blocks near the squad, up to 20 tries for a route
		float sum = 0;
		int count = 0;
		std::vector<int> nearby;
		for (int b = 0; b < blockCount; b++)
		{
			auto d = blockCentre[b] - centre;
			if (std::abs(d.x) <= 50 && std::abs(d.y) <= 50 && std::abs(d.z) <= 2)
			{
				sum += dangerAt(org, b);
				count++;
				nearby.push_back(b);
			}
		}
		if (nearby.empty())
		{
			return false;
		}
		in[8] = (int)(sum * 10 / count);
		out.inputCount = 9;
		auto &v = visits[org.id];
		v.resize(blockCount, 0);
		int least = INT32_MAX;
		for (auto b : nearby)
		{
			least = std::min(least, v[b]);
		}
		std::vector<int> choices;
		for (auto b : nearby)
		{
			if (v[b] == least)
			{
				choices.push_back(b);
			}
		}
		bool found = false;
		for (int t = 0; t < 20 && !choices.empty() && !found; t++)
		{
			const int pick = randBoundsExclusive(state.rng, 0, (int)choices.size());
			const int b = choices[pick];
			if (route(org, centreBlock, b, true).reached == 2)
			{
				out.hasTarget = true;
				out.target = blockCentre[b];
				found = true;
			}
			choices.erase(choices.begin() + pick);
		}
		if (!found)
		{
			return false;
		}
	}
	else if (action == 8)
	{
		// Withdraw: a random reachable block among those with the least danger
		in[8] = (int)dangerAt(org, centreBlock);
		std::vector<int> candidates;
		for (int b = 0; b < blockCount; b++)
		{
			candidates.push_back(b);
		}
		bool found = false;
		for (int t = 0; t < 21 && !candidates.empty() && !found; t++)
		{
			float least = 0;
			bool first = true;
			for (auto b : candidates)
			{
				const float d = std::max(0.0f, dangerAt(org, b));
				if (first || d < least)
				{
					least = d;
					first = false;
				}
			}
			std::vector<int> choices;
			for (auto b : candidates)
			{
				if (std::max(0.0f, dangerAt(org, b)) == least)
				{
					choices.push_back(b);
				}
			}
			const int b = choices[randBoundsExclusive(state.rng, 0, (int)choices.size())];
			auto r = route(org, centreBlock, b, true);
			if (r.reached == 2)
			{
				in[9] = (int)dangerAt(org, b);
				in[10] = r.sumCost;
				in[11] = r.sumCostDanger;
				out.hasTarget = true;
				out.target = blockCentre[b];
				found = true;
			}
			candidates.erase(std::find(candidates.begin(), candidates.end(), b));
		}
		if (!found)
		{
			return false;
		}
		out.inputCount = 12;
	}
	else if ((action >= 2 && action <= 7) || action == 9 || action == 10)
	{
		auto enemies = groupMembers(state, org, 1, group);
		if (enemies.empty())
		{
			return false;
		}
		const int e = (int)enemies.size();
		std::vector<std::array<StateRef<DamageType>, 2>> ourWeapons, theirWeapons;
		for (auto &m : members)
		{
			ourWeapons.push_back(weaponsOf(*m));
		}
		int sumDamage = 0, sumMovement = 0;
		std::vector<Vec3<int>> enemyPositions;
		std::vector<int64_t> uncertainty;
		for (auto &v : enemies)
		{
			auto &mem = memoryOf(org, *v);
			theirWeapons.push_back(mem.weapons);
			sumDamage += mem.damage;
			sumMovement += mem.movement;
			enemyPositions.push_back(blockCentre[mem.block]);
			const int64_t u = ((int64_t)mem.movement * (now - mem.lastSeen) / 10) / 4;
			uncertainty.push_back(u * u);
		}
		const Vec3<int> groupCentre = centreOf(enemyPositions);
		in[8] = (int)weaponsAgainst(state, 2, ourWeapons, enemies);
		in[9] = e;
		in[10] = sumDamage / e;
		in[11] = sumMovement / e;
		in[12] = spreadOf(enemyPositions, uncertainty);
		in[13] = (int)weaponsAgainst(state, 1, theirWeapons, members);
		// The lowest value among the organisation's other squads already going for the group
		int lowest = 100;
		for (auto &u : state.current_battle->units)
		{
			auto &d = units[u.first];
			if (u.second->owner != org || u.second->squadNumber == squad || d.squadOrder.slot < 0 ||
			    !active(*u.second))
			{
				continue;
			}
			for (auto &v : enemies)
			{
				auto &t = units[v->id].targetedBy;
				if (std::find(t.begin(), t.end(), d.squadOrder.slot) != t.end())
				{
					lowest = std::min(lowest, (int)std::lround(100 * d.squadOrder.value));
				}
			}
		}
		in[14] = lowest;
		const int groupBlock = blockAt(state, groupCentre);
		out.hasTarget = true;
		out.target = groupCentre;
		if (action <= 7)
		{
			const int k = (action - 2) % 2;
			const int m = (action - 2) / 2;
			if (groupBlock != centreBlock)
			{
				auto r = route(org, centreBlock, groupBlock, k == 0);
				if (r.reached != 2)
				{
					return false;
				}
				in[15] = r.sumCost;
				in[16] = r.sumCostDanger;
			}
			if (m == 2)
			{
				float sum = 0;
				for (int b = 0; b < blockCount; b++)
				{
					sum += dangerAt(org, b);
				}
				in[16] = blockCount ? (int)(sum / blockCount) : 0;
			}
			out.inputCount = 17;
		}
		else
		{
			// Intercept: blocks the squad reaches before any enemy of the group could
			std::vector<double> enemyTime(blockCount, 1e18), ourTime(blockCount, 1e18);
			auto spreadTimes = [&](int from, double start, int speed, std::vector<double> &t)
			{
				if (from < 0)
				{
					return;
				}
				std::vector<double> local(blockCount, 1e18);
				using Item = std::pair<double, int>;
				std::priority_queue<Item, std::vector<Item>, std::greater<Item>> queue;
				local[from] = start;
				queue.emplace(start, from);
				while (!queue.empty())
				{
					auto [c, b] = queue.top();
					queue.pop();
					if (c != local[b])
					{
						continue;
					}
					t[b] = std::min(t[b], c);
					for (auto &l : links[b])
					{
						const double nc = c + l.second * 10.0 / std::max(1, speed);
						if (nc < local[l.first])
						{
							local[l.first] = nc;
							queue.emplace(nc, l.first);
						}
					}
				}
			};
			for (auto &v : enemies)
			{
				auto &mem = memoryOf(org, *v);
				spreadTimes(mem.block, -(double)(now - mem.lastSeen), std::max(3, mem.movement),
				            enemyTime);
			}
			for (auto &m : members)
			{
				spreadTimes(blockOf(state, *m), 0, std::max(1, speedOf(*m) / 2), ourTime);
			}
			std::vector<int> held;
			int threatened = 0;
			for (int b = 0; b < blockCount; b++)
			{
				if (enemyTime[b] < 1e17)
				{
					threatened++;
					if (ourTime[b] < enemyTime[b])
					{
						held.push_back(b);
					}
				}
			}
			if (held.empty() || threatened == 0)
			{
				return false;
			}
			in[15] = (int)std::lround(100.0 * held.size() / threatened);
			out.inputCount = 16;
			// Each member goes to a held block the enemies would reach soonest
			std::sort(held.begin(), held.end(),
			          [&](int a, int b) { return enemyTime[a] < enemyTime[b]; });
			for (size_t i = 0; i < members.size(); i++)
			{
				out.memberTargets[members[i]->id] = blockCentre[held[i % held.size()]];
			}
		}
	}
	out.value = model.value(action, squadRow(state, members), in);
	return true;
}

bool BattleAIOriginal::giveUp(GameState &state, const StateRef<Organisation> &org, int squad,
                              float best)
{
	// Both the beta and the release skip this in battles in alien-owned buildings (the Alien
	// Dimension). The release also drops the withdraw and intercept actions there; the beta,
	// which OpenApoc follows, keeps them (doc/battle-ai-beta-comparison.md)
	auto &building = state.current_battle->mission_location_building;
	if (building && building->owner == state.getAliens())
	{
		return false;
	}
	auto members = squadMembers(state, org, squad);
	if (members.empty())
	{
		return false;
	}
	int sumMax = 0, sumHealth = 0, sumMorale = 0;
	for (auto &m : members)
	{
		if (units[m->id].squadOrder.action == 99)
		{
			return false;
		}
		sumMax += maxHealth(*m);
		sumHealth += health(*m);
		sumMorale += m->agent->modified_stats.morale;
	}
	int total = 0, conscious = 0;
	for (auto &u : state.current_battle->units)
	{
		if (u.second->owner == org && !u.second->retreated && !u.second->destroyed)
		{
			total++;
			conscious += u.second->isConscious() ? 1 : 0;
		}
	}
	const int n = (int)members.size();
	const float meanMax = (float)(sumMax / n);
	const float base = total && meanMax > 0
	                       ? (float)conscious / total * ((float)(sumHealth / n) / meanMax) *
	                             (float)(sumMorale / n) * 0.01f
	                       : 0.0f;
	// Game speed factor 1 (spec open question 8)
	const float e = (2.0f - best) * (1.0f / 150.0f) * 1.0f * 0.5f;
	const float p = e > 0 ? 1.0f - std::pow(std::max(0.0f, base), e) : 0.0f;
	if ((int)std::lround(p * 1000.0f) <= roll(state))
	{
		return false;
	}
	for (auto &m : members)
	{
		endOrder(state, units[m->id].squadOrder.slot);
	}
	return true;
}

void BattleAIOriginal::finishSquad(GameState &state, const StateRef<Organisation> &org, int squad)
{
	if (cycle.best.action == 0)
	{
		return;
	}
	if (giveUp(state, org, squad, cycle.best.value))
	{
		return;
	}
	const bool takeBest = roll(state) < 800 || cycle.drawn.action == 0;
	const Candidate &chosen = takeBest ? cycle.best : cycle.drawn;
	// Keep or replace the running order
	for (auto &m : squadMembers(state, org, squad))
	{
		auto &o = units[m->id].squadOrder;
		if (o.action == 0)
		{
			continue;
		}
		const bool replace =
		    (o.value == 0 && chosen.value > 0) || (o.value > 0 && chosen.value / o.value > 1.5f);
		if (!replace)
		{
			return;
		}
		endOrder(state, o.slot);
		break;
	}
	executeSquad(state, org, squad, chosen, takeBest);
}

void BattleAIOriginal::squadSettings(GameState &, const std::vector<sp<BattleUnit>> &members,
                                     int behaviour, int movement)
{
	for (auto &m : members)
	{
		if (units[m->id].individual)
		{
			continue;
		}
		setBehaviour(*m, behaviour);
		setMovement(*m, movement);
		setFire(*m, 3 - behaviour);
	}
}

void BattleAIOriginal::squadMove(GameState &state, const std::vector<sp<BattleUnit>> &members,
                                 Vec3<int> target, int moveKind)
{
	auto &battle = *state.current_battle;
	target = {std::clamp(target.x, 0, battle.size.x - 1),
	          std::clamp(target.y, 0, battle.size.y - 1),
	          std::clamp(target.z, 0, battle.size.z - 1)};
	for (auto &m : members)
	{
		// A group move takes the units back from individual control
		units[m->id].individual = false;
	}
	if (moveKind == 0 && members.size() > 1)
	{
		std::list<StateRef<BattleUnit>> list;
		for (auto &m : members)
		{
			list.emplace_back(&state, m->id);
		}
		battle.groupMove(state, list, target);
		return;
	}
	static const Vec2<int> DIRECTIONS[] = {{1, 0},  {1, 1},   {0, 1},  {-1, 1},
	                                       {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
	for (size_t i = 0; i < members.size(); i++)
	{
		Vec3<int> to = target;
		if (moveKind == 2)
		{
			// Spread: members fan out on rings around the target
			const int ring = 1 + (int)i / 8;
			to.x = std::clamp(to.x + DIRECTIONS[i % 8].x * ring, 0, battle.size.x - 1);
			to.y = std::clamp(to.y + DIRECTIONS[i % 8].y * ring, 0, battle.size.y - 1);
		}
		moveUnit(state, *members[i], to);
	}
}

void BattleAIOriginal::executeSquad(GameState &state, const StateRef<Organisation> &org, int squad,
                                    const Candidate &c, bool best)
{
	auto members = squadMembers(state, org, squad);
	if (members.empty())
	{
		return;
	}
	const int row = squadRow(state, members);
	const int slot = startExperience(c, row, false);
	int behaviour = 1, movement = 1, moveKind = 2;
	if (c.action >= 2 && c.action <= 7)
	{
		behaviour = movement = (c.action - 2) % 2 + 1;
		moveKind = (c.action - 2) / 2;
	}
	else if (c.action == 8)
	{
		movement = 2;
		moveKind = 0;
	}
	else if (c.action == 10)
	{
		behaviour = movement = 2;
	}
	else if (c.action == 11)
	{
		moveKind = 0;
	}
	squadSettings(state, members, behaviour, movement);
	int slowest = 0;
	if (c.action == 9 || c.action == 10)
	{
		for (auto &m : members)
		{
			auto it = c.memberTargets.find(m->id);
			if (it != c.memberTargets.end())
			{
				units[m->id].individual = false;
				moveUnit(state, *m, it->second);
				slowest = std::max(slowest, travelTime(*m, it->second));
			}
		}
	}
	else if (c.hasTarget)
	{
		squadMove(state, members, c.target, moveKind);
		for (auto &m : members)
		{
			slowest = std::max(slowest, travelTime(*m, c.target));
		}
	}
	Ticks deadline = now + slowest + DEADLINE_EXTRA;
	if (c.action == 11)
	{
		// Hold: an exponential wait with a mean of 250 ticks
		deadline += std::lround(-std::log((roll(state) + 1) * 0.001) * 250.0);
	}
	for (auto &m : members)
	{
		auto &o = units[m->id].squadOrder;
		o = {};
		o.slot = slot;
		o.action = c.action;
		o.row = row;
		o.value = c.value;
		o.best = best;
		o.deadline = deadline;
		o.hasTarget = c.hasTarget;
		o.target = c.target;
		o.moveKind = moveKind;
		units[m->id].squad = squad;
	}
	if (slot >= 0 && c.group >= 0)
	{
		for (auto &v : groupMembers(state, org, 1, c.group))
		{
			auto &t = units[v->id].targetedBy;
			if (t.size() < 20)
			{
				t.push_back(slot);
			}
		}
	}
	squadDecisions++;
	LogInfo("Battle AI: {0} squad {1} action {2} value {3} ({4})", org.id, squad, c.action, c.value,
	        best ? "best" : "drawn");
}

// ---------------------------------------------------------------------------------------------
// Units (spec 5)

int BattleAIOriginal::travelTime(const BattleUnit &u, Vec3<int> target) const
{
	int s = speedOf(u);
	switch (movementSetting(u))
	{
		case 0:
			s /= 3;
			break;
		case 1:
			s /= 2;
			break;
		default:
			break;
	}
	return distanceFigure(target - tileOf(u)) * 10 / std::max(1, s);
}

int BattleAIOriginal::unitRow(GameState &state, BattleUnit &u, int group)
{
	auto &d = units[u.id];
	if (d.squadOrder.slot < 0 || isBrainsucker(u))
	{
		return 1;
	}
	for (auto &v : groupMembers(state, u.owner, 0, group))
	{
		auto &t = units[v->id].targetedBy;
		if (memoryOf(u.owner, *v).seenUntil >= now &&
		    std::find(t.begin(), t.end(), d.squadOrder.slot) != t.end())
		{
			return 0;
		}
	}
	return 1;
}

bool BattleAIOriginal::unitInputs(GameState &state, BattleUnit &u, int group,
                                  std::array<int, BRAIN_MAX_INPUTS> &in)
{
	auto enemies = groupMembers(state, u.owner, 0, group);
	auto members = squadMembers(state, u.owner, u.squadNumber);
	if (enemies.empty())
	{
		return false;
	}
	if (members.empty())
	{
		members.push_back(state.current_battle->units[u.id]);
	}
	auto &d = units[u.id];
	in = {};
	const int movement = movementSetting(u);
	in[0] = movement == 0;
	in[1] = movement == 1;
	in[2] = movement == 2;
	in[3] = behaviourSetting(u);
	in[4] = u.kneeling_mode == KneelingMode::Kneeling ? 1 : 0;
	const int fire = fireSetting(u);
	in[5] = fire ? 4 - fire : 0;
	in[6] = maxHealth(u);
	in[7] = health(u);
	in[8] = speedOf(u);
	in[9] = d.hitsMade;
	in[10] = (int)weaponsAgainst(state, 2, {weaponsOf(u)}, enemies);
	// Best aiming error over the hands holding a loaded weapon
	int error = 1000;
	for (auto &e : {u.agent->rightHandItem, u.agent->leftHandItem})
	{
		if (e && e->type->type == AEquipmentType::Type::Weapon && e->getPayloadType())
		{
			error = std::min(error, std::max(1, 100 - e->getAccuracy(u.current_body_state,
			                                                         u.current_movement_state,
			                                                         u.fire_aiming_mode)));
		}
	}
	in[11] = error;
	const int n = (int)members.size();
	int sumMax = 0, sumHealth = 0, sumSpeed = 0, sumMade = 0;
	std::vector<Vec3<int>> positions;
	std::vector<std::array<StateRef<DamageType>, 2>> ourWeapons, theirWeapons;
	for (auto &m : members)
	{
		sumMax += maxHealth(*m);
		sumHealth += health(*m);
		sumSpeed += speedOf(*m);
		sumMade += units[m->id].hitsMade;
		positions.push_back(tileOf(*m));
		ourWeapons.push_back(weaponsOf(*m));
	}
	in[12] = n;
	in[13] = sumMax / n;
	in[14] = sumHealth / n;
	in[15] = sumSpeed / n;
	in[16] = sumMade * 10 / n;
	in[17] = spreadOf(positions);
	in[18] = (int)weaponsAgainst(state, 2, ourWeapons, enemies);
	const int e = (int)enemies.size();
	int sumDamage = 0, sumMovement = 0;
	std::vector<Vec3<int>> enemyPositions;
	std::vector<int64_t> uncertainty;
	for (auto &v : enemies)
	{
		auto &mem = memoryOf(u.owner, *v);
		theirWeapons.push_back(mem.weapons);
		sumDamage += mem.damage;
		sumMovement += mem.movement;
		enemyPositions.push_back(blockCentre[mem.block]);
		const int64_t r = ((int64_t)mem.movement * (now - mem.lastSeen) / 10) / 4;
		uncertainty.push_back(r * r);
	}
	in[19] = e;
	in[20] = sumDamage / e;
	in[21] = sumMovement / e;
	in[22] = spreadOf(enemyPositions, uncertainty);
	in[23] = (int)weaponsAgainst(state, 1, theirWeapons, members);
	in[24] = distanceFigure(centreOf(positions) - centreOf(enemyPositions));
	return true;
}

void BattleAIOriginal::fixedRoutine(GameState &state, BattleUnit &u, int group)
{
	// Brainsuckers, hyperworms and poppers go for the nearest unit of the nearest group
	const bool sucker = isBrainsucker(u);
	sp<BattleUnit> target;
	float nearest = 0;
	Vec3<int> targetTile;
	for (auto &v : groupMembers(state, u.owner, 0, group))
	{
		if (!active(*v))
		{
			continue;
		}
		if (sucker && (v->brainSucker || v->agent->type->immuneToBrainsuckers))
		{
			continue;
		}
		auto &m = memoryOf(u.owner, *v);
		const Vec3<int> where = m.seenUntil >= now ? tileOf(*v) : blockCentre[m.block];
		const float d = glm::distance((Vec3<float>)where, u.position);
		if (!target || d < nearest)
		{
			target = v;
			nearest = d;
			targetTile = where;
		}
	}
	if (!target)
	{
		return;
	}
	setBehaviour(u, 2);
	setMovement(u, 2);
	auto here = tileOf(u);
	if (std::abs(here.x - targetTile.x) > 1 || std::abs(here.y - targetTile.y) > 1 ||
	    here.z != targetTile.z)
	{
		moveUnit(state, u, targetTile);
	}
	auto &o = units[u.id].unitOrder;
	o = {};
	o.action = -1;
	o.deadline = now + travelTime(u, targetTile);
	o.hasTarget = true;
	o.target = targetTile;
}

void BattleAIOriginal::executeUnit(GameState &state, BattleUnit &u, int action, int group)
{
	auto &battle = *state.current_battle;
	auto &o = units[u.id].unitOrder;
	o.hasTarget = false;
	switch (action)
	{
		case 101:
		case 102:
		case 103:
			setMovement(u, action - 101);
			break;
		case 104:
			setBehaviour(u, std::min(2, behaviourSetting(u) + 1));
			break;
		case 105:
			setBehaviour(u, std::max(0, behaviourSetting(u) - 1));
			break;
		case 106:
			u.setKneelingMode(KneelingMode::Kneeling);
			break;
		case 107:
			u.setKneelingMode(KneelingMode::None);
			break;
		case 108:
			setFire(u, (fireSetting(u) + 1) % 4);
			break;
		case 109:
			setFire(u, (fireSetting(u) + 3) % 4);
			break;
		case 110:
		{
			// Into range of the nearest enemy of the group the organisation sees
			sp<BattleUnit> enemy;
			float nearest = 0;
			for (auto &v : groupMembers(state, u.owner, 0, group))
			{
				if (memoryOf(u.owner, *v).seenUntil < now || !active(*v))
				{
					continue;
				}
				const float d = glm::distance(v->position, u.position);
				if (!enemy || d < nearest)
				{
					enemy = v;
					nearest = d;
				}
			}
			if (!enemy)
			{
				break;
			}
			int range = 1;
			for (auto &e : {u.agent->rightHandItem, u.agent->leftHandItem})
			{
				if (e && e->type->type == AEquipmentType::Type::Weapon && e->getPayloadType())
				{
					const int error = std::max(1, 100 - e->getAccuracy(u.current_body_state,
					                                                   u.current_movement_state,
					                                                   u.fire_aiming_mode));
					range = std::max(range, 500 / error);
				}
			}
			range = std::min(range, 15);
			if (nearest <= range)
			{
				break;
			}
			auto dir = glm::normalize(u.position - enemy->position);
			Vec3<int> to = (Vec3<int>)(enemy->position + dir * (float)range);
			to = {std::clamp(to.x, 0, battle.size.x - 1), std::clamp(to.y, 0, battle.size.y - 1),
			      std::clamp(to.z, 0, battle.size.z - 1)};
			moveUnit(state, u, to);
			o.hasTarget = true;
			o.target = to;
			break;
		}
		case 111:
		{
			// A step into a neighbouring block on the far side from the group, running
			const int b = blockOf(state, u);
			auto &g = groups[u.owner.id][0];
			if (b < 0 || group < 0 || group >= (int)g.centres.size())
			{
				break;
			}
			const auto away = (Vec3<float>)blockCentre[b] - g.centres[group];
			int bestBlock = -1;
			float bestScore = 0;
			for (auto &l : links[b])
			{
				const float score =
				    glm::dot((Vec3<float>)(blockCentre[l.first] - blockCentre[b]), away);
				if (score > bestScore)
				{
					bestScore = score;
					bestBlock = l.first;
				}
			}
			if (bestBlock < 0)
			{
				break;
			}
			setMovement(u, 2);
			moveUnit(state, u, blockCentre[bestBlock]);
			o.hasTarget = true;
			o.target = blockCentre[bestBlock];
			break;
		}
		case 112:
		{
			auto start = units[u.id].startPosition;
			if (tileOf(u) != start)
			{
				moveUnit(state, u, start);
				o.hasTarget = true;
				o.target = start;
			}
			break;
		}
		default:
			break;
	}
}

void BattleAIOriginal::unitStep(GameState &state)
{
	auto &battle = *state.current_battle;
	std::vector<sp<BattleUnit>> candidates;
	for (auto &u : battle.units)
	{
		if (controls(u.second->owner) && active(*u.second) && units[u.first].individual &&
		    u.second->moraleState == MoraleState::Normal &&
		    (battle.mode == Battle::Mode::RealTime ||
		     (u.second->owner == battle.currentActiveOrganisation &&
		      !turnDoneUnits.count(u.first))))
		{
			candidates.push_back(u.second);
		}
	}
	if (candidates.empty())
	{
		return;
	}
	unitCycle = (unitCycle + 1) % candidates.size();
	auto &u = *candidates[unitCycle];
	auto &d = units[u.id];
	auto org = u.owner;
	if (battle.mode == Battle::Mode::TurnBased)
	{
		turnDoneUnits.insert(u.id);
	}

	// The unit's nearest enemy group
	computeGroups(state, org, 0);
	auto &g = groups[org.id][0];
	int group = -1;
	float nearest = 0;
	for (size_t i = 0; i < g.centres.size(); i++)
	{
		const float dd = glm::distance(g.centres[i], u.position);
		if (group < 0 || dd < nearest)
		{
			group = (int)i;
			nearest = dd;
		}
	}
	if (group < 0)
	{
		return;
	}
	if (isFixedRoutineUnit(u))
	{
		if (d.unitOrder.action == 0 || d.unitOrder.deadline <= now)
		{
			fixedRoutine(state, u, group);
		}
		return;
	}
	Candidate c;
	c.group = group;
	c.inputCount = BRAIN_MAX_INPUTS;
	if (!unitInputs(state, u, group, c.inputs))
	{
		return;
	}
	const int row = unitRow(state, u, group);
	int bestAction = 0, drawnAction = 0;
	float bestValue = 0, drawnValue = 0, total = 0;
	for (int action = 101; action <= 112; action++)
	{
		const float v = model.value(action, row, c.inputs);
		if (bestAction == 0 || v > bestValue)
		{
			bestAction = action;
			bestValue = v;
		}
		total += v;
		if (v > 0 && roll(state) < v * 1000.0f / total)
		{
			drawnAction = action;
			drawnValue = v;
		}
	}
	const bool takeBest = roll(state) < 800 || drawnAction == 0;
	c.action = takeBest ? bestAction : drawnAction;
	c.value = takeBest ? bestValue : drawnValue;
	if (org == state.getCivilian() || total <= 0)
	{
		c.action = 112;
	}
	// Keep or replace the running individual order
	auto &o = d.unitOrder;
	if (o.action != 0 && o.deadline > now)
	{
		const bool replace =
		    (o.value == 0 && c.value > 0) || (o.value > 0 && c.value / o.value > 1.25f);
		if (!replace)
		{
			return;
		}
	}
	if (o.slot >= 0)
	{
		endOrder(state, o.slot);
	}
	executeUnit(state, u, c.action, group);
	unitDecisions++;
	const int slot = startExperience(c, row, true);
	o.slot = slot;
	o.action = c.action;
	o.row = row;
	o.value = c.value;
	o.best = takeBest;
	o.deadline = now + std::max(36, o.hasTarget ? travelTime(u, o.target) : 0);
	if (d.squadOrder.action != 0 && o.hasTarget)
	{
		d.squadOrder.deadline += travelTime(u, o.target);
	}
}

// ---------------------------------------------------------------------------------------------
// Item layer (spec 8)

namespace
{
// Kinds that never use items (the original's unit +0x2B8 by kind)
const char *const NO_ITEM_KINDS[] = {"AGENTTYPE_BRAINSUCKER",
                                     "AGENTTYPE_CHRYSALIS",
                                     "AGENTTYPE_HYPERWORM",
                                     "AGENTTYPE_MEGASPAWN",
                                     "AGENTTYPE_MICRONOID_AGGREGATE",
                                     "AGENTTYPE_MULTIWORM",
                                     "AGENTTYPE_MULTIWORM_EGG",
                                     "AGENTTYPE_POPPER",
                                     "AGENTTYPE_PSIMORPH",
                                     "AGENTTYPE_QUEENSPAWN",
                                     "AGENTTYPE_SPITTER"};

bool usesItems(const BattleUnit &u)
{
	// Units without an inventory (civilians) have no slot to hold an item in
	if (!u.agent->type->inventory)
	{
		return false;
	}
	for (auto id : NO_ITEM_KINDS)
	{
		if (isType(u, id))
		{
			return false;
		}
	}
	return true;
}

// Distance figure for item values: 16 + the original's distance figure
int itemDistance(Vec3<int> a, Vec3<int> b) { return 16 + distanceFigure(a - b); }

bool within(Vec3<int> a, Vec3<int> b) // within 1 tile across, same level
{
	return std::abs(a.x - b.x) <= 1 && std::abs(a.y - b.y) <= 1 && a.z == b.z;
}

bool inHand(const AEquipment &e)
{
	return e.equippedSlotType == EquipmentSlotType::RightHand ||
	       e.equippedSlotType == EquipmentSlotType::LeftHand;
}

// Inventory space in use (the original's +0x478; 38 at most)
int spaceInUse(const BattleUnit &u)
{
	int used = 0;
	for (auto &e : u.agent->equipment)
	{
		if (e->type->type != AEquipmentType::Type::Armor)
		{
			used += e->type->equipscreen_size.x * e->type->equipscreen_size.y;
		}
	}
	return used;
}

// Relation weight of the blast evaluation (table 0x1D3428)
int relationWeight(const StateRef<Organisation> &org, const StateRef<Organisation> &other)
{
	if (org == other)
	{
		return 100;
	}
	switch (org->isRelatedTo(other))
	{
		case Organisation::Relation::Allied:
			return 100;
		case Organisation::Relation::Unfriendly:
			return -45;
		case Organisation::Relation::Hostile:
			return -100;
		default:
			return 0;
	}
}

enum class PayloadKind
{
	Other,
	Smoke,
	Gas,
	Explosive
};

PayloadKind payloadKind(const AEquipmentType &p)
{
	if (!p.damage_type)
	{
		return PayloadKind::Other;
	}
	auto &dt = *p.damage_type;
	if (dt.effectType == DamageType::EffectType::Smoke)
	{
		return PayloadKind::Smoke;
	}
	if (dt.blockType == DamageType::BlockType::Gas || dt.blockType == DamageType::BlockType::Fire)
	{
		return PayloadKind::Gas;
	}
	if (dt.blockType == DamageType::BlockType::Physical && p.explosion_depletion_rate > 0)
	{
		return PayloadKind::Explosive;
	}
	return PayloadKind::Other;
}

// A payload's raw power: damage^3 / depletion^2
float payloadPower(const AEquipmentType &p)
{
	const float d = (float)p.damage;
	const float r = (float)std::max(1, p.explosion_depletion_rate);
	return d * d * d / (r * r);
}
} // namespace

bool BattleAIOriginal::itemUser(GameState &state, const BattleUnit &u) const
{
	auto &battle = *state.current_battle;
	return controls(u.owner) && active(u) && u.moraleState == MoraleState::Normal && usesItems(u) &&
	       (battle.mode == Battle::Mode::RealTime || u.owner == battle.currentActiveOrganisation);
}

float BattleAIOriginal::payloadQuality(GameState &state, const AEquipmentType &payload) const
{
	if (!payload.damage_type)
	{
		return 1.0f;
	}
	const float mean = meanWeaponRow(state, 2, payload.damage_type);
	return std::max(0.0f, 20.0f * mean - 950.0f) / 50.0f;
}

int BattleAIOriginal::blastValue(GameState &state, const BattleUnit &u,
                                 const AEquipmentType &payload, Vec3<int> point)
{
	auto &battle = *state.current_battle;
	if (!payload.damage_type)
	{
		return 0;
	}
	auto &dt = *payload.damage_type;
	const bool alwaysHarms = dt.blockType == DamageType::BlockType::Physical ||
	                         dt.blockType == DamageType::BlockType::Psionic;
	int value = 0;
	for (auto &e : battle.units)
	{
		auto &v = *e.second;
		if (v.isDead() || v.retreated || !v.tileObject)
		{
			continue;
		}
		const auto d = tileOf(v) - point;
		if (std::abs(d.x) > 11 || std::abs(d.y) > 11 || std::abs(d.z) > 7)
		{
			continue;
		}
		if (v.owner != u.owner && memoryOf(u.owner, v).seenUntil < now)
		{
			continue;
		}
		const int reach = std::max({std::abs(d.x), std::abs(d.y), std::abs(d.z)});
		const int damage = payload.damage - payload.explosion_depletion_rate * reach;
		if (damage <= 0)
		{
			continue;
		}
		if (!alwaysHarms)
		{
			auto it = dt.modifiers.find(v.agent->type->damage_modifier);
			if (it != dt.modifiers.end() && it->second <= 0)
			{
				continue;
			}
		}
		value -= relationWeight(u.owner, v.owner) * damage;
	}
	return value;
}

bool BattleAIOriginal::bestTarget(GameState &state, BattleUnit &u, const AEquipmentType &payload,
                                  int &value, Vec3<int> &point)
{
	auto &battle = *state.current_battle;
	auto org = u.owner;
	const auto here = tileOf(u);
	const auto kind = payloadKind(payload);
	if (kind == PayloadKind::Other)
	{
		return false;
	}
	const int range = std::max(1, payload.range / 24);
	auto inRange = [&](Vec3<int> p)
	{
		return std::abs(p.x - here.x) <= range && std::abs(p.y - here.y) <= range &&
		       std::abs(p.z - here.z) <= range && p.x >= 0 && p.y >= 0 && p.z >= 0 &&
		       p.x < battle.size.x && p.y < battle.size.y && p.z < battle.size.z;
	};
	auto inSight = [&](Vec3<int> p)
	{ return u.hasLineToPosition(Vec3<float>(p) + Vec3<float>(0.5f, 0.5f, 0.5f), true); };
	bool found = false;
	auto consider = [&](Vec3<int> p, int v)
	{
		if (!found || v > value)
		{
			found = true;
			value = v;
			point = p;
		}
	};
	auto &d = units[u.id];
	const auto &order = d.unitOrder.action != 0 ? d.unitOrder : d.squadOrder;
	const auto trigger = payload.trigger_type;

	if (kind == PayloadKind::Smoke)
	{
		// Cover a move away from the nearest enemy in sight
		sp<BattleUnit> enemy;
		int nearest = 0;
		for (auto &e : battle.units)
		{
			auto &v = *e.second;
			if (!active(v) || !isThreat(org, v) || memoryOf(org, v).seenUntil < now ||
			    !u.hasLineToUnit(e.second, true))
			{
				continue;
			}
			const auto dv = tileOf(v) - here;
			const int dd = dv.x * dv.x + dv.y * dv.y + dv.z * dv.z;
			if (!enemy || dd < nearest)
			{
				enemy = e.second;
				nearest = dd;
			}
		}
		if (enemy)
		{
			const auto away = here - tileOf(*enemy);
			const auto move = order.hasTarget ? order.target - here : Vec3<int>{0, 0, 0};
			if (move.x * away.x + move.y * away.y + move.z * away.z > 0 || d.squadOrder.action == 8)
			{
				const int r =
				    (payload.damage - 1) / std::max(1, payload.explosion_depletion_rate) + 1;
				const auto dir = glm::normalize(Vec3<float>(tileOf(*enemy) - here));
				const Vec3<int> p = here + Vec3<int>(glm::round(dir * (float)r));
				if (inRange(p))
				{
					consider(p, blastValue(state, u, payload, p) + 10000);
				}
			}
		}
		return found;
	}

	if (trigger == TriggerType::Proximity)
	{
		// A point in the block the unit is heading for
		const int b = order.hasTarget ? blockAt(state, order.target) : -1;
		if (b >= 0)
		{
			auto &lb = *battle.losBlocks[b];
			const Vec3<int> p = {randBoundsExclusive(state.rng, lb.start.x, lb.end.x),
			                     randBoundsExclusive(state.rng, lb.start.y, lb.end.y),
			                     randBoundsExclusive(state.rng, lb.start.z, lb.end.z)};
			if (inRange(p))
			{
				const int v = blastValue(state, u, payload, p);
				consider(p, v == 0 ? 50000 : v);
			}
		}
		return found;
	}

	// The unit's current target
	auto target = u.targetUnit ? u.targetUnit : u.focusUnit;
	if (target && active(*target) && inRange(tileOf(*target)))
	{
		consider(tileOf(*target), blastValue(state, u, payload, tileOf(*target)));
	}
	if (trigger == TriggerType::Boomeroid)
	{
		return found;
	}
	// The nearest enemy group centre in sight
	computeGroups(state, org, 0);
	auto &g = groups[org.id][0];
	int group = -1;
	float nearest = 0;
	for (size_t i = 0; i < g.centres.size(); i++)
	{
		const float dd = glm::distance(g.centres[i], u.position);
		if (group < 0 || dd < nearest)
		{
			group = (int)i;
			nearest = dd;
		}
	}
	if (group >= 0)
	{
		const Vec3<int> c = g.centres[group];
		if (inRange(c) && inSight(c))
		{
			consider(c, blastValue(state, u, payload, c));
		}
	}
	if (kind != PayloadKind::Explosive)
	{
		return found;
	}
	// Up to four neighbouring blocks in sight, by their priority
	const int b = blockOf(state, u);
	if (b >= 0)
	{
		int n = 0;
		for (auto &l : links[b])
		{
			if (n++ >= 4)
			{
				break;
			}
			const auto c = blockCentre[l.first];
			if (inRange(c) && inSight(c))
			{
				consider(c, blastValue(state, u, payload, c) +
				                4 * battle.losBlocks[l.first]->ai_target_priority);
			}
		}
	}
	// The most powerful explosive lying in sight that the organisation did not drop
	sp<BattleItem> charge;
	float power = 0;
	for (auto &bi : battle.items)
	{
		if (!bi->item || bi->item->ownerOrganisation == org)
		{
			continue;
		}
		const Vec3<int> p = bi->position;
		auto payloadType = bi->item->getPayloadType();
		if (!payloadType || payloadKind(*payloadType) != PayloadKind::Explosive ||
		    !battle.getVisible(org, p.x, p.y, p.z) || !inRange(p) || !inSight(p))
		{
			continue;
		}
		const float pw = payloadPower(*payloadType);
		if (pw > power)
		{
			power = pw;
			charge = bi;
		}
	}
	if (charge)
	{
		const Vec3<int> p = charge->position;
		consider(p, blastValue(state, u, payload, p) + (int)std::min(power, 1e6f));
	}
	return found;
}

void BattleAIOriginal::itemStep(GameState &state)
{
	auto &battle = *state.current_battle;
	auto &p = itemPass;
	if (!p.started)
	{
		p.best.clear();
		p.bestIndex.clear();
		p.pending.clear();
		for (size_t n = 0; n < orgs.size() && p.pending.empty(); n++)
		{
			p.orgIndex = (p.orgIndex + 1) % orgs.size();
			for (auto &u : battle.units)
			{
				if (u.second->owner == orgs[p.orgIndex] && itemUser(state, *u.second))
				{
					p.pending.push_back(u.first);
				}
			}
		}
		if (p.pending.empty())
		{
			return;
		}
		p.started = true;
		return;
	}
	if (!p.pending.empty())
	{
		// One unit per tick
		auto id = p.pending.back();
		p.pending.pop_back();
		auto it = battle.units.find(id);
		if (it != battle.units.end() && itemUser(state, *it->second))
		{
			valueItems(state, *it->second);
		}
		return;
	}
	// Every unit valued: each takes its best item, and they act in random order
	p.started = false;
	std::map<UString, ItemOption> chosen;
	for (auto &e : p.best)
	{
		auto &c = chosen[e.first];
		if (e.second.value > c.value)
		{
			c = e.second;
		}
	}
	std::vector<UString> order;
	for (auto &c : chosen)
	{
		order.push_back(c.first);
	}
	for (int i = (int)order.size() - 1; i > 0; i--)
	{
		std::swap(order[i], order[randBoundsInclusive(state.rng, 0, i)]);
	}
	for (auto &id : order)
	{
		auto it = battle.units.find(id);
		if (it != battle.units.end() && itemUser(state, *it->second))
		{
			actOnItem(state, *it->second, chosen[id]);
		}
	}
	p.best.clear();
	p.bestIndex.clear();
}

void BattleAIOriginal::valueItems(GameState &state, BattleUnit &u)
{
	auto &battle = *state.current_battle;
	auto org = u.owner;
	const auto here = tileOf(u);
	std::vector<ItemOption> options;
	for (auto &e : u.agent->equipment)
	{
		if (e->type->type != AEquipmentType::Type::Armor)
		{
			ItemOption o;
			o.item = e;
			o.mine = true;
			options.push_back(o);
		}
	}
	for (auto &bi : battle.items)
	{
		const Vec3<int> p = bi->position;
		// Armed items (primed grenades, mines, pods) are left alone
		if (bi->item && bi->item->type->type != AEquipmentType::Type::Armor && !bi->item->primed &&
		    !bi->falling && bi->tileObject && battle.getVisible(org, p.x, p.y, p.z))
		{
			ItemOption o;
			o.item = bi->item;
			o.ground = bi;
			options.push_back(o);
		}
	}
	for (auto &e : battle.units)
	{
		auto &w = *e.second;
		if (&w == &u || w.isDead() || w.retreated || !w.tileObject || !usesItems(w))
		{
			continue;
		}
		const bool down = !w.isConscious();
		const bool carrierSeen = down && (w.owner == org || memoryOf(org, w).seenUntil >= now);
		const bool squadMate =
		    !down && w.owner == org && w.moraleState == MoraleState::Normal && tileOf(w) != here;
		const bool enemy = !down && isThreat(org, w) && memoryOf(org, w).lastSeen >= 0;
		if (!carrierSeen && !squadMate && !enemy)
		{
			continue;
		}
		for (auto &item : w.agent->equipment)
		{
			if (item->type->type == AEquipmentType::Type::Armor || (enemy && !inHand(*item)))
			{
				continue;
			}
			ItemOption o;
			o.item = item;
			o.holder = {&state, w.id};
			o.enemy = enemy;
			options.push_back(o);
		}
	}
	for (auto &o : options)
	{
		if (!valueItem(state, u, o) || o.value <= 0)
		{
			continue;
		}
		auto key = o.item.get();
		auto it = itemPass.bestIndex.find(key);
		if (it == itemPass.bestIndex.end())
		{
			itemPass.bestIndex[key] = itemPass.best.size();
			itemPass.best.push_back({u.id, o});
			continue;
		}
		auto &b = itemPass.best[it->second];
		if (o.value > b.second.value ||
		    (o.value == b.second.value && randBoundsInclusive(state.rng, 0, 1) == 0))
		{
			b = {u.id, o};
		}
	}
}

bool BattleAIOriginal::valueItem(GameState &state, BattleUnit &u, ItemOption &o)
{
	using Type = AEquipmentType::Type;
	auto org = u.owner;
	const auto here = tileOf(u);
	auto &e = *o.item;
	const Vec3<int> where = o.ground   ? Vec3<int>(o.ground->position)
	                        : o.holder ? tileOf(*o.holder)
	                                   : here;
	const float dist = (float)itemDistance(here, where);
	float v = 1000.0f;
	if (o.enemy)
	{
		// Go for near, recently seen enemies whose weapons do little to this unit
		auto &m = memoryOf(org, *o.holder);
		const int target = targetClass(u);
		float s = 0;
		int parts = 0;
		for (auto part : BODY_PARTS)
		{
			parts++;
			for (auto &w : m.weapons)
			{
				if (w)
				{
					s += tableEntry(state, 1, w, armourClass(u, part), target);
				}
			}
		}
		v = 256000.0f / dist / dist * 20.0f / ((float)(now - m.lastSeen) + 20.0f) * (parts + 1) /
		    (s + parts + 1);
	}
	else if (!o.mine)
	{
		v = 256000.0f / dist / dist;
		if (o.holder && o.holder->isConscious() &&
		    (e.type->type == Type::Weapon || e.type->type == Type::Ammo) &&
		    u.hasLineToUnit(state.current_battle->units.at(o.holder.id), true))
		{
			v = 1000.0f;
		}
		if (units[u.id].individual && !within(here, where))
		{
			v /= 2;
		}
	}
	if (!o.mine)
	{
		// Room for it
		const int space = 38 - spaceInUse(u);
		const int size = e.type->equipscreen_size.x * e.type->equipscreen_size.y;
		if (space <= 0 || size > space)
		{
			return false;
		}
		v = v * (float)(space * space - size * size) / (float)(space * space + size * size);
	}

	// What the unit carries
	auto &carried = u.agent->equipment;
	auto roundsOf = [&](const StateRef<AEquipmentType> &clip)
	{
		int r = 0;
		for (auto &c : carried)
		{
			if (c->type == clip)
			{
				r += c->ammo;
			}
		}
		return r;
	};
	auto gunsUsing = [&](const StateRef<AEquipmentType> &clip)
	{
		int w = 0;
		for (auto &c : carried)
		{
			if (c->type->type == Type::Weapon && c->type->ammo_types.count(clip))
			{
				w++;
			}
		}
		return w;
	};
	auto hasType = [&](Type t)
	{
		for (auto &c : carried)
		{
			if (c->type->type == t)
			{
				return true;
			}
		}
		return false;
	};
	auto targetAdjust = [&](const AEquipmentType &p, float value, bool &hasTarget, Vec3<int> &point)
	{
		int t = 0;
		hasTarget = false;
		if (!bestTarget(state, u, p, t, point))
		{
			return value - 1.0f;
		}
		if (t < 0)
		{
			return value * 1000.0f / (1000.0f - t);
		}
		hasTarget = true;
		return value * (3.0f * t + 1000.0f) / (t + 1000.0f);
	};

	switch (e.type->type)
	{
		case Type::Weapon:
		{
			const bool builtIn = e.type->ammo_types.empty();
			if (!builtIn && !e.payloadType)
			{
				return false;
			}
			std::vector<StateRef<AEquipmentType>> kinds;
			if (builtIn)
			{
				kinds.push_back(e.type);
			}
			else
			{
				for (auto &a : e.type->ammo_types)
				{
					if (kinds.size() < 3)
					{
						kinds.push_back(a);
					}
				}
			}
			auto target = u.targetUnit ? u.targetUnit : u.focusUnit;
			bool any = false;
			float best = 0;
			for (auto &p : kinds)
			{
				float vk = v;
				if (!target || !active(*target))
				{
					if (p->range < 120)
					{
						vk = vk * p->range / 120.0f;
					}
				}
				else
				{
					const auto dv = tileOf(*target) - here;
					const float dd =
					    std::sqrt(576.0f * (dv.x * dv.x + dv.y * dv.y) + 1600.0f * dv.z * dv.z);
					if (p->range < dd)
					{
						vk = vk * p->range / dd;
					}
					const int error = std::max(1, 100 - e.getAccuracy(u.current_body_state,
					                                                  u.current_movement_state,
					                                                  u.fire_aiming_mode));
					vk = 2.0f * vk / (dd * error / 24000.0f + 1.0f);
				}
				const bool loaded = builtIn || e.payloadType == p;
				const int r = builtIn ? 0 : roundsOf(p);
				const int full = std::max(1, p->max_ammo);
				const int inGun = loaded ? e.ammo : 0;
				const int w = builtIn ? 1 : gunsUsing(p);
				if (loaded && o.mine)
				{
					vk = vk * (2.0f * inGun + r + full) / (float)(r + full);
				}
				else if (!o.mine)
				{
					vk = vk * (2.0f * r + 1) / (r + 1.0f) + 1.0f;
				}
				if ((o.mine && w == 0) || (!o.mine && w < 2))
				{
					const int r2 = r + 2 * inGun;
					vk = vk * (4.0f * r2 + 5.0f * full) / (float)(r2 + 2 * full);
				}
				bool hasTarget = false;
				Vec3<int> point;
				if (payloadKind(*p) == PayloadKind::Explosive)
				{
					vk = targetAdjust(*p, vk, hasTarget, point);
				}
				vk *= payloadQuality(state, *p);
				if (!any || vk > best)
				{
					any = true;
					best = vk;
					o.hasTarget = hasTarget && loaded;
					o.target = point;
					// The fullest clip of this ammo, unless no fuller than what is loaded
					o.clip = nullptr;
					for (auto &c : carried)
					{
						if (!builtIn && c->type == p && (!o.clip || c->ammo > o.clip->ammo))
						{
							o.clip = c;
						}
					}
					if (o.clip && loaded && o.clip->ammo <= e.ammo)
					{
						o.clip = nullptr;
					}
				}
			}
			v = best;
			break;
		}
		case Type::Grenade:
		{
			if (e.primed)
			{
				return false;
			}
			int n = 0;
			for (auto &c : carried)
			{
				n += c->type == e.type ? 1 : 0;
			}
			v = o.mine ? v * (n + 1) / (n + 2.0f) : v / (n + 2.0f);
			int t = 0;
			Vec3<int> point;
			if (bestTarget(state, u, *e.type, t, point) && t > 0)
			{
				v = 24.0f * v * t / (t + 1000.0f);
				o.hasTarget = true;
				o.target = point;
			}
			else
			{
				// Nothing to throw at: a carried grenade stays where it is
				if (o.mine)
				{
					return false;
				}
				const float power = payloadPower(*e.type);
				v = 128.0f * v * power / (power + 2000.0f);
			}
			v *= payloadQuality(state, *e.type);
			break;
		}
		case Type::Ammo:
		{
			if (gunsUsing(e.type) == 0)
			{
				return false;
			}
			const int r = roundsOf(e.type);
			v = o.mine ? 15.0f * r * v / (r - e.ammo + 1.0f) + 1.0f
			           : 15.0f * (e.ammo + r) * v / (r + 1.0f);
			if (payloadKind(*e.type) == PayloadKind::Explosive)
			{
				bool hasTarget = false;
				Vec3<int> point;
				v = targetAdjust(*e.type, v, hasTarget, point);
			}
			v *= payloadQuality(state, *e.type);
			break;
		}
		case Type::MindShield:
		case Type::DisruptorShield:
		case Type::CloakingField:
			// Moved into a hand when carried; picked up or taken from a squad member only when
			// the unit has none. One already in a hand works by itself, so it needs no action.
			if (o.mine ? inHand(e) : (o.enemy || hasType(e.type->type)))
			{
				return false;
			}
			v *= 12;
			break;
		case Type::MindBender:
		{
			v *= 24;
			StateRef<BattleUnit> target;
			PsiStatus status = PsiStatus::NotEngaged;
			const float option = psiOption(state, u, *e.type, target, status);
			if (option > 0)
			{
				v = v * option / (option + 500.0f);
			}
			else if (hasType(Type::MindBender))
			{
				return false;
			}
			break;
		}
		case Type::Teleporter:
		{
			if (!u.canMove())
			{
				return false;
			}
			// Share of the organisation's units that carry one
			int all = 0, with = 0;
			for (auto &w : state.current_battle->units)
			{
				if (w.second->owner == org && active(*w.second))
				{
					all++;
					for (auto &c : w.second->agent->equipment)
					{
						if (c->type->type == Type::Teleporter)
						{
							with++;
							break;
						}
					}
				}
			}
			const float share = all > 0 ? 100.0f * with / all : 0.0f;
			if (!o.mine)
			{
				if (hasType(Type::Teleporter))
				{
					return false;
				}
				v = 24.0f * v * (share + 100.0f) / 200.0f;
			}
			else
			{
				auto &d = units[u.id];
				const auto &order = d.unitOrder.action != 0 ? d.unitOrder : d.squadOrder;
				float t = order.hasTarget ? (float)travelTime(u, order.target) : 0.0f;
				if (d.individual)
				{
					t *= 2;
				}
				v = share * (24.0f * v * t / (t + 200.0f)) / 100.0f;
			}
			break;
		}
		case Type::MotionScanner:
		case Type::MediKit:
			// Only the player's units pick these up
			return false;
		case Type::Armor:
		case Type::Brainsucker:
		case Type::Popper:
		case Type::Spawner:
			return false;
		default:
			// Loot: picked up only
			if (o.mine || o.enemy || o.holder)
			{
				return false;
			}
			v = 16.0f * v / 3.0f;
			break;
	}
	o.value = v;
	return true;
}

void BattleAIOriginal::startPause(BattleUnit &u)
{
	units[u.id].pausedUntil = now + (behaviourSetting(u) + 1) * ORDER_PAUSE;
}

bool BattleAIOriginal::reactionsPaused(const BattleUnit &u) const
{
	auto it = units.find(u.id);
	return it != units.end() && now < it->second.pausedUntil;
}

void BattleAIOriginal::moveUnit(GameState &state, BattleUnit &u, Vec3<int> target)
{
	u.setMission(state, BattleUnitMission::gotoLocation(u, target));
	startPause(u);
}

void BattleAIOriginal::resumeOrder(GameState &state, BattleUnit &u)
{
	auto &d = units[u.id];
	auto &o = d.unitOrder.action != 0 ? d.unitOrder : d.squadOrder;
	if (o.action != 0 && o.hasTarget && tileOf(u) != o.target && u.canMove())
	{
		moveUnit(state, u, o.target);
	}
}

void BattleAIOriginal::actOnItem(GameState &state, BattleUnit &u, const ItemOption &o)
{
	auto &battle = *state.current_battle;
	if (!o.item || u.isAttacking() || u.isThrowing())
	{
		return;
	}
	auto &e = o.item;
	using Type = AEquipmentType::Type;
	if (o.mine || o.enemy)
	{
		units[u.id].fetching = false;
	}
	if (o.enemy)
	{
		// The item is in an enemy's hand: attack the enemy
		auto it = battle.units.find(o.holder.id);
		if (it == battle.units.end() || !active(*it->second) || e->ownerAgent != it->second->agent)
		{
			return;
		}
		const auto status = u.canAttackUnit(state, it->second);
		if (status != WeaponStatus::NotFiring && u.startAttacking(state, o.holder, status))
		{
			startPause(u);
			itemActions++;
		}
		return;
	}
	if (o.mine)
	{
		if (e->ownerAgent != u.agent)
		{
			return;
		}
		if (e->type->type == Type::Ammo)
		{
			// Into a gun in hand that takes it and holds fewer rounds
			for (auto &g : {u.agent->rightHandItem, u.agent->leftHandItem})
			{
				if (g && g->type->type == Type::Weapon && g->type->ammo_types.count(e->type) &&
				    (g->payloadType != e->type || g->ammo < e->ammo))
				{
					g->loadAmmo(state, e);
					itemActions++;
					return;
				}
			}
			return;
		}
		if (!inHand(*e))
		{
			// Into a free hand, or in place of the right hand's item. A shield or field goes in
			// the left hand when the right one is busy, so the unit keeps its weapon.
			auto slot = EquipmentSlotType::RightHand;
			const bool field = e->type->type == Type::MindShield ||
			                   e->type->type == Type::DisruptorShield ||
			                   e->type->type == Type::CloakingField;
			if (u.agent->rightHandItem && (field || !u.agent->leftHandItem) && !e->type->two_handed)
			{
				slot = EquipmentSlotType::LeftHand;
			}
			UnitAIHelper::ensureItemInSlot(state, e, slot);
			itemActions++;
			return;
		}
		if (o.clip && e->type->type == Type::Weapon && o.clip->ownerAgent == u.agent)
		{
			e->loadAmmo(state, o.clip);
			itemActions++;
			return;
		}
		if (!o.hasTarget)
		{
			return;
		}
		if (e->type->type == Type::Grenade)
		{
			if (e->getCanThrow(u, o.target) &&
			    u.setMission(state, BattleUnitMission::throwItem(u, e, o.target)))
			{
				e->prime(e->getPayloadType()->trigger_type != TriggerType::Boomeroid, 0, 12.0f);
				itemActions++;
			}
		}
		else if (e->type->type == Type::Weapon && e->canFire(state))
		{
			const auto status = e == u.agent->rightHandItem ? WeaponStatus::FiringRightHand
			                                                : WeaponStatus::FiringLeftHand;
			if (u.startAttacking(state, o.target, status))
			{
				itemActions++;
			}
		}
		return;
	}
	// Somewhere else: walk to it, take it when within reach
	sp<BattleUnit> holder;
	if (o.holder)
	{
		auto it = battle.units.find(o.holder.id);
		if (it == battle.units.end() || e->ownerAgent != it->second->agent)
		{
			return;
		}
		holder = it->second;
	}
	else if (!o.ground || e->ownerItem.lock() != o.ground || !o.ground->tileObject || e->primed)
	{
		return;
	}
	const Vec3<int> where = holder ? tileOf(*holder) : Vec3<int>(o.ground->position);
	auto &d = units[u.id];
	if (!within(tileOf(u), where))
	{
		// Already on its way there
		if (d.fetching && d.fetchTarget == where && !u.missions.empty())
		{
			return;
		}
		if (u.canMove())
		{
			d.fetching = true;
			d.fetchTarget = where;
			moveUnit(state, u, where);
			itemActions++;
		}
		return;
	}
	// A free hand, else any free place
	Vec2<int> place = {-1, -1};
	if (!u.agent->rightHandItem)
	{
		place = u.agent->findFirstSlotByType(EquipmentSlotType::RightHand, e->type);
	}
	else if (!u.agent->leftHandItem)
	{
		place = u.agent->findFirstSlotByType(EquipmentSlotType::LeftHand, e->type);
	}
	if (place.x < 0)
	{
		place = u.agent->findFirstSlot(e->type);
	}
	if (place.x < 0)
	{
		return;
	}
	if (battle.mode == Battle::Mode::TurnBased && !u.spendTU(state, u.getPickupCost()))
	{
		return;
	}
	if (holder)
	{
		holder->agent->removeEquipment(state, e);
	}
	u.agent->addEquipment(state, place, e);
	if (o.ground)
	{
		o.ground->die(state, false, false);
	}
	itemActions++;
	d.fetching = false;
	resumeOrder(state, u);
}

// ---------------------------------------------------------------------------------------------
// Psionic layer (spec 8)

float BattleAIOriginal::psiOption(GameState &state, BattleUnit &u, const AEquipmentType &bender,
                                  StateRef<BattleUnit> &target, PsiStatus &status)
{
	auto &battle = *state.current_battle;
	auto org = u.owner;
	const float energy = (float)u.agent->modified_stats.psi_energy;
	if (energy <= 0)
	{
		return 0.0f;
	}
	// Control, stun and panic, with their cost and upkeep (table 0x1C6F20), in random order
	struct Attack
	{
		PsiStatus status;
		int cost, upkeep;
	};
	std::array<Attack, 3> attacks = {
	    {{PsiStatus::Control, 32, 4}, {PsiStatus::Stun, 16, 5}, {PsiStatus::Panic, 10, 3}}};
	for (int i = 2; i > 0; i--)
	{
		std::swap(attacks[i], attacks[randBoundsInclusive(state.rng, 0, i)]);
	}
	StateRef<AEquipmentType> benderRef = {&state, bender.id};
	float best = 0.0f;
	for (auto &e : battle.units)
	{
		auto &v = *e.second;
		if (!active(v) || v.moraleState != MoraleState::Normal || !isThreat(org, v) ||
		    memoryOf(org, v).seenUntil < now)
		{
			continue;
		}
		StateRef<BattleUnit> ref = {&state, v.id};
		// The target's weapons against itself (victim side) and against this unit (attacker side)
		const auto weapons = memoryOf(org, v).weapons;
		float a = 0, s = 0;
		for (auto part : BODY_PARTS)
		{
			for (auto &w : weapons)
			{
				if (w)
				{
					a += tableEntry(state, 2, w, armourClass(v, part), targetClass(v));
					s += tableEntry(state, 1, w, armourClass(u, part), targetClass(u));
				}
			}
		}
		for (auto &at : attacks)
		{
			float value = 1000.0f;
			if (u.psiTarget != ref || u.psiStatus != at.status)
			{
				const int chance = u.getPsiChanceForEquipment(ref, at.status, benderRef);
				value = std::max(0.0f, energy - at.cost) * 1000.0f / energy * chance / 100.0f;
			}
			value = value * std::max(0.0f, energy - at.upkeep) / energy;
			switch (at.status)
			{
				case PsiStatus::Control:
					value = 4.0f * value * (a + s) / (a + s + 400.0f);
					break;
				case PsiStatus::Stun:
					value = 2.0f * value * s / (s + 200.0f);
					break;
				case PsiStatus::Panic:
					value = 100.0f * value / (s + 200.0f);
					break;
				default:
					value = 0;
					break;
			}
			if (value > best)
			{
				best = value;
				target = ref;
				status = at.status;
			}
		}
	}
	return best;
}

void BattleAIOriginal::psiStep(GameState &state)
{
	auto &battle = *state.current_battle;
	// Every tick in both modes, as in the pre-release beta (the release runs it in real time
	// only, doc/battle-ai-beta-comparison.md); in turn-based, units of the side whose turn it is
	std::vector<sp<BattleUnit>> candidates;
	for (auto &u : battle.units)
	{
		if (controls(u.second->owner) && active(*u.second) &&
		    u.second->moraleState == MoraleState::Normal &&
		    (battle.mode == Battle::Mode::RealTime ||
		     u.second->owner == battle.currentActiveOrganisation))
		{
			candidates.push_back(u.second);
		}
	}
	if (candidates.empty())
	{
		return;
	}
	psiCycle = (psiCycle + 1) % candidates.size();
	auto &u = *candidates[psiCycle];
	sp<AEquipment> bender;
	for (auto &e : {u.agent->rightHandItem, u.agent->leftHandItem})
	{
		if (e && e->type->type == AEquipmentType::Type::MindBender)
		{
			bender = e;
			break;
		}
	}
	if (!bender || u.isAttacking())
	{
		return;
	}
	StateRef<BattleUnit> target;
	PsiStatus status = PsiStatus::NotEngaged;
	if (psiOption(state, u, *bender->type, target, status) <= 0 || !target)
	{
		return;
	}
	if (u.psiStatus == status && u.psiTarget == target)
	{
		return;
	}
	if (u.psiStatus != PsiStatus::NotEngaged)
	{
		u.stopAttackPsi(state);
	}
	if (u.startAttackPsi(state, target, status, bender->type))
	{
		psiAttacks++;
	}
}

// ---------------------------------------------------------------------------------------------
// Teleporters (the pre-release beta's routine, doc/battle-ai-beta-comparison.md)

void BattleAIOriginal::teleportStep(GameState &state)
{
	auto &battle = *state.current_battle;
	std::vector<sp<BattleUnit>> candidates;
	for (auto &u : battle.units)
	{
		if (controls(u.second->owner) && active(*u.second) &&
		    u.second->moraleState == MoraleState::Normal &&
		    (battle.mode == Battle::Mode::RealTime ||
		     u.second->owner == battle.currentActiveOrganisation))
		{
			candidates.push_back(u.second);
		}
	}
	// From where the last pass stopped, the first unit that can jump does
	for (size_t n = 0; n < candidates.size(); n++)
	{
		teleportCycle = (teleportCycle + 1) % candidates.size();
		auto &u = *candidates[teleportCycle];
		auto &d = units[u.id];
		// A squad member exploring walks
		if (!d.individual && d.squadOrder.action == 1)
		{
			continue;
		}
		// Only a unit on its way somewhere
		Vec3<int> destination = {-1, -1, -1};
		for (auto &m : u.missions)
		{
			if (m->type == BattleUnitMission::Type::GotoLocation)
			{
				destination = m->targetLocation;
				break;
			}
		}
		if (destination.x < 0 || destination == tileOf(u))
		{
			continue;
		}
		// The teleporter in hand with the most charge; a squad member keeps a reserve
		sp<AEquipment> teleporter;
		for (auto &e : {u.agent->rightHandItem, u.agent->leftHandItem})
		{
			if (e && e->type->type == AEquipmentType::Type::Teleporter &&
			    (!teleporter || e->ammo > teleporter->ammo))
			{
				teleporter = e;
			}
		}
		if (!teleporter)
		{
			continue;
		}
		const int charge =
		    d.individual ? teleporter->ammo : std::max(0, teleporter->ammo - TELEPORT_RESERVE);
		if (charge < u.getTeleporterCharge(destination) ||
		    !u.canAfford(state, u.getTeleporterCost()))
		{
			continue;
		}
		// Land on the destination, or else the first free tile around it: 8 directions 2 and 3
		// tiles out, then 4 directions 4 tiles out
		static const Vec2<int> DIRECTIONS[] = {{1, 0},  {1, 1},   {0, 1},  {-1, 1},
		                                       {-1, 0}, {-1, -1}, {0, -1}, {1, -1}};
		auto &map = u.tileObject->map;
		for (int i = 0; i < 21; i++)
		{
			Vec3<int> to = destination;
			if (i > 0)
			{
				const int k = i - 1;
				to.x += DIRECTIONS[k % 8].x * (k / 8 + 2);
				to.y += DIRECTIONS[k % 8].y * (k / 8 + 2);
			}
			if (!map.tileIsValid(to))
			{
				continue;
			}
			auto t = map.getTile(to);
			if (!t->getPassable(u.isLarge(), u.agent->type->bodyType->maxHeight) ||
			    t->getUnitIfPresent(true, true, false, nullptr, false, u.isLarge()) ||
			    (!u.canFly() && !t->getCanStand(u.isLarge())))
			{
				continue;
			}
			if (u.setMission(state, BattleUnitMission::teleport(u, teleporter, to)))
			{
				itemActions++;
			}
			return;
		}
	}
}

// ---------------------------------------------------------------------------------------------
// Learning (spec 1, 6)

int BattleAIOriginal::startExperience(const Candidate &c, int row, bool unitOrder)
{
	int free = -1;
	for (int i = 0; i < (int)slots.size() && free < 0; i++)
	{
		if (slots[i].state == 0)
		{
			free = i;
		}
	}
	if (free < 0)
	{
		// All taken: the waiting ones are given up without a grade
		for (auto &s : slots)
		{
			s = {};
		}
		for (auto &u : units)
		{
			u.second.squadOrder.slot = -1;
			u.second.unitOrder.slot = -1;
			u.second.targetedBy.clear();
		}
		free = 0;
	}
	auto &s = slots[free];
	s = {};
	s.state = 1;
	s.unitOrder = unitOrder;
	s.experience.net = c.action;
	s.experience.inputCount = c.inputCount;
	s.experience.inputs = c.inputs;
	s.experience.outcomeClass = row * 3;
	return free;
}

void BattleAIOriginal::endOrder(GameState &state, int slot)
{
	if (slot < 0 || slot >= (int)slots.size())
	{
		return;
	}
	auto &s = slots[slot];
	for (auto &u : units)
	{
		for (auto *o : {&u.second.squadOrder, &u.second.unitOrder})
		{
			if (o->slot == slot)
			{
				*o = {};
			}
		}
		u.second.targetedBy.remove(slot);
	}
	if (s.state != 1)
	{
		return;
	}
	// Outcome: damage dealt against damage taken while the order ran
	int outcome;
	if (s.taken == 0)
	{
		outcome = s.dealt == 0 ? 1 : 2;
	}
	else
	{
		const float r = s.dealt / s.taken;
		outcome = r <= 0.58f ? 0 : r <= 1.71f ? 1 : 2;
	}
	// Individual orders where nothing happened are kept only one time in ten
	const bool keep = !s.unitOrder || s.dealt != 0 || s.taken != 0 || roll(state) < 100;
	if (keep)
	{
		auto e = s.experience;
		e.outcomeClass += outcome;
		std::ostringstream out;
		out << e.net << ' ' << e.inputCount << ' ' << e.outcomeClass;
		for (int i = 0; i < e.inputCount; i++)
		{
			out << ' ' << e.inputs[i];
		}
		out << ";\n";
		state.battleAIExperience += out.str();
		learned = true;
		experiencesGraded++;
	}
	s = {};
}

void BattleAIOriginal::checkDeadlines(GameState &state)
{
	std::set<int> due;
	for (auto &u : units)
	{
		for (auto *o : {&u.second.squadOrder, &u.second.unitOrder})
		{
			if (o->action != 0 && o->deadline <= now)
			{
				if (o->slot >= 0)
				{
					due.insert(o->slot);
				}
				else
				{
					*o = {};
				}
			}
		}
	}
	for (auto slot : due)
	{
		endOrder(state, slot);
	}
}

void BattleAIOriginal::battleEnded(GameState &state)
{
	if (!initialised)
	{
		return;
	}
	// Running orders end with the battle
	for (int i = 0; i < (int)slots.size(); i++)
	{
		if (slots[i].state == 1)
		{
			endOrder(state, i);
		}
	}
	// Kept in files, so it carries over to later battles and games (the weapon tables change on
	// every hit, the experiences only when an order was graded)
	if (learned)
	{
		auto records = readExperiences(state);
		if (records.size() > EXPERIENCE_MAX)
		{
			records.erase(records.begin(), records.end() - EXPERIENCE_MAX);
			writeExperiences(state, records);
		}
		state.battleAIModelRebuilt = true;
		LogInfo("Battle AI: learned from the battle, {0} experiences", records.size());
	}
	saveLearningData(state, learned);
	learned = false;
}

} // namespace OpenApoc
