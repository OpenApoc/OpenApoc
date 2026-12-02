#include "game/state/battle/ai/battleaioriginal.h"
#include "framework/data.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleunit.h"
#include "game/state/battle/battleunitmission.h"
#include "game/state/gamestate.h"
#include "game/state/rules/aequipmenttype.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemapsector.h"
#include "game/state/rules/battle/damage.h"
#include "game/state/shared/aequipment.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "library/strings_format.h"
#include <algorithm>
#include <cmath>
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

void BattleAIOriginal::ensureLearningData(GameState &state)
{
	if (!state.battleAIExperience.empty())
	{
		return;
	}
	auto file = fw().data->fs.open("xcom3/tacdata/exper0.dat");
	if (!file)
	{
		LogWarning("Battle AI: no EXPER0.DAT, starting without experience");
		return;
	}
	auto size = file.size();
	auto data = file.readAll();
	writeExperiences(state, BrainModel::parseExperienceFile(
	                            std::vector<uint8_t>(data.get(), data.get() + size)));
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
		if (!(r >> e.net >> e.inputCount >> e.outcomeClass))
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
		out << ';';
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
	ensureLearningData(state);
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
			u.second->setMission(state, BattleUnitMission::gotoLocation(*u.second, o.target));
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
		members[i]->setMission(state, BattleUnitMission::gotoLocation(*members[i], to));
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
				m->setMission(state, BattleUnitMission::gotoLocation(*m, it->second));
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
		u.setMission(state, BattleUnitMission::gotoLocation(u, targetTile));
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
			u.setMission(state, BattleUnitMission::gotoLocation(u, to));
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
			u.setMission(state, BattleUnitMission::gotoLocation(u, blockCentre[bestBlock]));
			o.hasTarget = true;
			o.target = blockCentre[bestBlock];
			break;
		}
		case 112:
		{
			auto start = units[u.id].startPosition;
			if (tileOf(u) != start)
			{
				u.setMission(state, BattleUnitMission::gotoLocation(u, start));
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
		out << ';';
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
	if (!learned)
	{
		return;
	}
	auto records = readExperiences(state);
	if (records.size() > EXPERIENCE_MAX)
	{
		records.erase(records.begin(), records.end() - EXPERIENCE_MAX);
		writeExperiences(state, records);
	}
	state.battleAIModelRebuilt = true;
	learned = false;
	LogInfo("Battle AI: learned from the battle, {0} experiences", records.size());
}

} // namespace OpenApoc
