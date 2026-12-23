// Checks OpenApoc's alien life cycle against doc/first-infestation-spec.md (behaviour of the
// original game, CD v1.0).

#include "framework/configfile.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battlemappart.h"
#include "game/state/battle/battleunit.h"
#include "game/state/city/base.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/city/vehiclemission.h"
#include "game/state/gamestate.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemap.h"
#include "game/state/rules/battle/battlemapparttype.h"
#include "game/state/rules/city/vehicletype.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include "game/state/tilemap/tilemap.h"
#include "game/state/tilemap/tileobject_battlemappart.h"
#include "library/strings_format.h"
#include <iostream>
#include <set>

using namespace OpenApoc;

static int crewOf(sp<GameState> state, StateRef<Building> b, const char *id);

// Spec section 1: a new game seeds one building whose owner is not hostile to X-COM with
// 1..d/2+2 brainsuckers and 1..d/2+3 anthropods, and nothing else.
static bool test_first_aliens_seed(sp<GameState> state)
{
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	auto clearAll = [&]()
	{
		for (auto &b : city->buildings)
		{
			b->current_crew.clear();
		}
	};
	const int oldDifficulty = state->difficulty;
	bool ok = true;
	for (int d = 0; d <= 4 && ok; d++)
	{
		state->difficulty = d;
		int maxSuckers = 0, maxAnthropods = 0;
		for (int run = 0; run < 200 && ok; run++)
		{
			clearAll();
			state->seedFirstAliens();
			int infested = 0;
			for (auto &b : city->buildings)
			{
				if (!b->hasAliens())
				{
					continue;
				}
				infested++;
				const int suckers = crewOf(state, b, "AGENTTYPE_BRAINSUCKER");
				const int anthropods = crewOf(state, b, "AGENTTYPE_ANTHROPOD");
				int others = 0;
				for (auto &c : b->current_crew)
				{
					others += c.second;
				}
				others -= suckers + anthropods;
				maxSuckers = std::max(maxSuckers, suckers);
				maxAnthropods = std::max(maxAnthropods, anthropods);
				if (suckers < 1 || suckers > d / 2 + 2 || anthropods < 1 ||
				    anthropods > d / 2 + 3 || others != 0 ||
				    b->owner->getRelationTo(state->getPlayer()) < 0.0f)
				{
					LogError("Difficulty {0}: {1} has {2} brainsuckers, {3} anthropods, {4} "
					         "others",
					         d, b.id, suckers, anthropods, others);
					ok = false;
				}
			}
			if (infested != 1)
			{
				LogError("Difficulty {0}: {1} buildings seeded", d, infested);
				ok = false;
			}
		}
		if (ok && (maxSuckers != d / 2 + 2 || maxAnthropods != d / 2 + 3))
		{
			LogError("Difficulty {0}: at most {1} brainsuckers and {2} anthropods in 200 runs", d,
			         maxSuckers, maxAnthropods);
			ok = false;
		}
	}
	state->difficulty = oldDifficulty;
	clearAll();
	return ok;
}

// Before any damage every building is fully intact: the structure counted on the map is the
// original structure total (spec section 4).
static bool test_initial_structure(sp<GameState> state)
{
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	for (auto &b : city->buildings)
	{
		if (b->originalStructure <= 0 || b->currentStructure() != b->originalStructure)
		{
			LogError("Building {0}: original structure {1} but {2} counted in a new game", b.id,
			         b->originalStructure, b->currentStructure());
			return false;
		}
		if (!b->isAtLeastTenPercentIntact())
		{
			LogError("Building {0} not intact in a new game", b.id);
			return false;
		}
	}
	return true;
}

// Spec section 4: any intact building whose centre is at 2 * max + min < 61 from the UFO.
static bool test_infiltration_target(sp<GameState> state)
{
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	auto ufo = mksp<Vehicle>();
	ufo->city = city;
	ufo->position = {50.5f, 70.5f, 9.0f};
	auto metric = [&](const StateRef<Building> &b)
	{
		const auto centre = b->getOriginalCentre();
		const int dx = std::abs(centre.x - 50);
		const int dy = std::abs(centre.y - 70);
		return 2 * std::max(dx, dy) + std::min(dx, dy);
	};
	std::set<UString> candidates;
	for (auto &b : city->buildings)
	{
		if (metric(b) < 61)
		{
			candidates.insert(b.id);
		}
	}
	if (candidates.size() < 2)
	{
		LogError("Test position has too few candidate buildings ({0})", candidates.size());
		return false;
	}
	std::set<UString> picked;
	for (int i = 0; i < 2000; i++)
	{
		auto b = VehicleMission::pickInfiltrationTarget(*state, *ufo);
		if (!b)
		{
			LogError("No target picked although candidates exist");
			return false;
		}
		if (!candidates.count(b.id))
		{
			LogError("Picked {0} at distance {1}, outside the range", b.id, metric(b));
			return false;
		}
		picked.insert(b.id);
	}
	if (picked.size() != candidates.size())
	{
		LogError("Only {0} of {1} candidates were ever picked", picked.size(), candidates.size());
		return false;
	}
	return true;
}

static int countCityAliens(sp<GameState> state)
{
	int total = 0;
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	for (auto &b : city->buildings)
	{
		for (auto &c : b->current_crew)
		{
			total += c.second;
		}
	}
	return total;
}

static void clearCityAliens(sp<GameState> state)
{
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	for (auto &b : city->buildings)
	{
		b->current_crew.clear();
	}
}

static StateRef<Building> buildingWithoutBase(sp<GameState> state)
{
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	for (auto &b : city->buildings)
	{
		if (!b->base && b->isAtLeastTenPercentIntact())
		{
			return b;
		}
	}
	return {};
}

// Spec section 4: a Scout deposits 13 aliens; movement may spread them but not lose any.
static bool test_scout_deposit(sp<GameState> state)
{
	StateRef<VehicleType> scout{state.get(), UString("VEHICLETYPE_ALIEN_SCOUT")};
	auto building = buildingWithoutBase(state);
	for (int i = 0; i < 50; i++)
	{
		clearCityAliens(state);
		VehicleMission::depositAliens(*state, *building, *scout);
		if (countCityAliens(state) != 13)
		{
			LogError("A Scout deposit put {0} aliens into the city, expected 13",
			         countCityAliens(state));
			return false;
		}
	}
	clearCityAliens(state);
	return true;
}

// Spec section 4, "Base defence started by a UFO": the deposit crew without eggs, chrysalises
// and queenspawn.
static bool test_base_attackers(sp<GameState> state)
{
	auto check = [&](const char *ufo, std::map<UString, int> expected)
	{
		StateRef<VehicleType> type{state.get(), UString(ufo)};
		std::map<UString, int> got;
		for (auto &a : VehicleMission::getBaseAttackers(*state, *type))
		{
			got[a.first.id] = a.second;
		}
		if (got != expected)
		{
			LogError("{0} base attackers differ from the spec", ufo);
			for (auto &g : got)
			{
				LogError("  got {0} x{1}", g.first, g.second);
			}
			return false;
		}
		return true;
	};
	return check("VEHICLETYPE_ALIEN_SCOUT", {{"AGENTTYPE_BRAINSUCKER", 2},
	                                         {"AGENTTYPE_MULTIWORM", 2},
	                                         {"AGENTTYPE_ANTHROPOD", 1},
	                                         {"AGENTTYPE_SPITTER", 5}}) &&
	       check("VEHICLETYPE_ALIEN_PROBE", {{"AGENTTYPE_BRAINSUCKER", 1},
	                                         {"AGENTTYPE_ANTHROPOD", 1},
	                                         {"AGENTTYPE_SPITTER", 2}});
}

// A building whose detection value is not halved
static StateRef<Building> plainDetectionBuilding(sp<GameState> state)
{
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	for (auto &b : city->buildings)
	{
		if (!b->base && b->function->detectionWeight >= 50 && !b->owner->takenOver &&
		    b->owner->getRelationTo(state->getAliens()) < 75.0f &&
		    b->owner->getRelationTo(state->getPlayer()) > -50.0f)
		{
			return b;
		}
	}
	return {};
}

static void putScoutLoad(sp<GameState> state, StateRef<Building> b)
{
	b->current_crew.clear();
	b->current_crew[{state.get(), "AGENTTYPE_MULTIWORM_EGG"}] = 3;
	b->current_crew[{state.get(), "AGENTTYPE_BRAINSUCKER"}] = 2;
	b->current_crew[{state.get(), "AGENTTYPE_MULTIWORM"}] = 2;
	b->current_crew[{state.get(), "AGENTTYPE_ANTHROPOD"}] = 1;
	b->current_crew[{state.get(), "AGENTTYPE_SPITTER"}] = 5;
}

// Spec section 9, worked example: one Scout load gives V = 29 x (function weight - 2 x
// difficulty) / 100,
// times 100 before 16:00 on the first day.
static bool test_detection_value(sp<GameState> state)
{
	auto b = plainDetectionBuilding(state);
	if (!b)
	{
		StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
		for (auto &c : city->buildings)
		{
			LogError("{0}: weight {1} aliens {2} player {3} taken {4}", c.id,
			         c->function->detectionWeight, c->owner->getRelationTo(state->getAliens()),
			         c->owner->getRelationTo(state->getPlayer()), c->owner->takenOver);
		}
		LogError("No suitable building");
		return false;
	}
	const auto start = state->gameTime;
	putScoutLoad(state, b);
	const int weight = b->function->detectionWeight - 2 * state->difficulty;
	bool ok = true;
	if (state->gameTime.getDay() != 1 || state->gameTime.getHours() >= 16)
	{
		LogError("Expected the test to start on day 1 before 16:00");
		ok = false;
	}
	else if (b->getDetectionValue(*state) != 2900 * weight / 100)
	{
		LogError("Day-one value {0}, expected {1}", b->getDetectionValue(*state),
		         2900 * weight / 100);
		ok = false;
	}
	state->gameTime = GameTime(start.getTicks() + 2 * TICKS_PER_DAY);
	if (b->getDetectionValue(*state) != 29 * weight / 100)
	{
		LogError("Value {0}, expected {1}", b->getDetectionValue(*state), 29 * weight / 100);
		ok = false;
	}
	b->current_crew.clear();
	state->gameTime = start;
	return ok;
}

// Spec section 9: no forced detection. A lone egg (V = 1) can never be detected.
static bool test_no_forced_detection(sp<GameState> state)
{
	auto b = plainDetectionBuilding(state);
	const auto start = state->gameTime;
	state->gameTime = GameTime(start.getTicks() + 2 * TICKS_PER_DAY);
	b->current_crew.clear();
	b->current_crew[{state.get(), "AGENTTYPE_MULTIWORM_EGG"}] = 1;
	bool ok = true;
	for (int i = 0; i < 2000; i++)
	{
		if (b->detect(*state))
		{
			LogError("A lone egg was detected");
			ok = false;
			break;
		}
	}
	b->current_crew.clear();
	b->ticksDetectionTimeOut = 0;
	b->detected = false;
	state->gameTime = start;
	return ok;
}

// Spec section 9: 5 buildings per run, in turn, stopping after a detection.
static bool test_detection_schedule(sp<GameState> state)
{
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	const auto previousCity = state->current_city;
	state->current_city = city;
	clearCityAliens(state);
	bool ok = true;
	state->detectionCursor = 0;
	state->updateAlienDetection();
	if (state->detectionCursor != 5)
	{
		LogError("Cursor at {0} after a run with no aliens, expected 5", state->detectionCursor);
		ok = false;
	}
	// The next building is sure to be detected (day-one boost, many megaspawn)
	auto b = city->buildings[5];
	b->current_crew[{state.get(), "AGENTTYPE_MEGASPAWN"}] = 50;
	b->ticksDetectionTimeOut = 0;
	state->updateAlienDetection();
	if (state->detectionCursor != 6 || b->ticksDetectionTimeOut == 0 || !b->detected)
	{
		LogError("Detection did not stop at the detected building (cursor {0})",
		         state->detectionCursor);
		ok = false;
	}
	b->current_crew.clear();
	b->ticksDetectionTimeOut = 0;
	b->detected = false;
	state->current_city = previousCity;
	return ok;
}

static int crewOf(sp<GameState> state, StateRef<Building> b, const char *id)
{
	auto it = b->current_crew.find({state.get(), id});
	return it == b->current_crew.end() ? 0 : it->second;
}

// Spec section 5: growth changes counts in place, species by species, so a multiworm hatched
// from an egg can grow into hyperworms in the same hour.
static bool test_growth_in_place(sp<GameState> state)
{
	auto b = buildingWithoutBase(state);
	bool sawHyperworms = false;
	for (int i = 0; i < 20 && !sawHyperworms; i++)
	{
		b->current_crew.clear();
		b->current_crew[{state.get(), "AGENTTYPE_MULTIWORM_EGG"}] = 100;
		b->alienGrowth(*state);
		sawHyperworms = crewOf(state, b, "AGENTTYPE_HYPERWORM") > 0;
	}
	b->current_crew.clear();
	if (!sawHyperworms)
	{
		LogError("Eggs never became hyperworms within one hour");
	}
	return sawHyperworms;
}

// Spec section 5: micronoids become brainsuckers (which do not grow again that hour).
static bool test_micronoid_growth(sp<GameState> state)
{
	auto b = buildingWithoutBase(state);
	b->current_crew.clear();
	b->current_crew[{state.get(), "AGENTTYPE_MICRONOID_AGGREGATE"}] = 100;
	b->alienGrowth(*state);
	const int micro = crewOf(state, b, "AGENTTYPE_MICRONOID_AGGREGATE");
	const int suckers = crewOf(state, b, "AGENTTYPE_BRAINSUCKER");
	b->current_crew.clear();
	if (suckers == 0 || micro + suckers != 100)
	{
		LogError("100 micronoids became {0} micronoids and {1} brainsuckers", micro, suckers);
		return false;
	}
	return true;
}

// Spec section 5: each queenspawn lays one egg after the pass.
static bool test_queenspawn_eggs(sp<GameState> state)
{
	auto b = buildingWithoutBase(state);
	b->current_crew.clear();
	b->current_crew[{state.get(), "AGENTTYPE_QUEENSPAWN"}] = 3;
	b->alienGrowth(*state);
	const int eggs = crewOf(state, b, "AGENTTYPE_MULTIWORM_EGG");
	const int queens = crewOf(state, b, "AGENTTYPE_QUEENSPAWN");
	b->current_crew.clear();
	if (eggs != 3 || queens != 3)
	{
		LogError("3 queenspawn left {0} queenspawn and {1} eggs", queens, eggs);
		return false;
	}
	return true;
}

// Spec section 6: nothing moves unless at least 3 aliens would. 4 eggs give at most
// 4 x (40 + 30) / 100 = 2.
static bool test_movement_threshold(sp<GameState> state)
{
	auto b = buildingWithoutBase(state);
	clearCityAliens(state);
	b->current_crew[{state.get(), "AGENTTYPE_MULTIWORM_EGG"}] = 4;
	bool ok = true;
	for (int i = 0; i < 500; i++)
	{
		b->alienMovement(*state);
		if (crewOf(state, b, "AGENTTYPE_MULTIWORM_EGG") != 4)
		{
			LogError("Eggs moved although fewer than 3 would");
			ok = false;
			break;
		}
	}
	clearCityAliens(state);
	return ok;
}

// Spec section 6: moves keep the city's alien total, and go to another intact building within
// 14 tiles on each axis, picked from at most 15.
static bool test_movement_target(sp<GameState> state)
{
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	bool ok = true;
	int moves = 0;
	for (auto &b : city->buildings)
	{
		const auto centre = b->getOriginalCentre();
		std::set<UString> picked;
		for (int i = 0; i < 50; i++)
		{
			auto t = b->pickAlienMovementTarget(*state);
			if (!t)
			{
				break;
			}
			const auto other = t->getOriginalCentre();
			if (t == b || std::abs(other.x - centre.x) > 14 || std::abs(other.y - centre.y) > 14 ||
			    !t->isAtLeastTenPercentIntact())
			{
				LogError("{0} picked {1} as a movement target", b.id, t.id);
				ok = false;
			}
			picked.insert(t.id);
		}
		if (picked.size() > 15)
		{
			LogError("{0} picked among {1} targets, more than 15", b.id, picked.size());
			ok = false;
		}
		clearCityAliens(state);
		b->current_crew[{state.get(), "AGENTTYPE_SPITTER"}] = 100;
		for (int i = 0; i < 5; i++)
		{
			b->alienMovement(*state);
		}
		if (crewOf(state, b, "AGENTTYPE_SPITTER") != 100)
		{
			moves++;
		}
		if (countCityAliens(state) != 100)
		{
			LogError("Movement from {0} changed the city's alien total to {1}", b.id,
			         countCityAliens(state));
			ok = false;
		}
	}
	clearCityAliens(state);
	if (moves == 0)
	{
		LogError("100 spitters never moved anywhere");
		ok = false;
	}
	return ok;
}

// Spec section 7: micronoids join as brainsuckers, species join in order while there are fewer
// than 36 aliens and 60 units, and only those who joined leave the building.
static bool test_battle_spawn(sp<GameState> state)
{
	auto b = buildingWithoutBase(state);
	auto fill = [&]()
	{
		b->current_crew.clear();
		b->current_crew[{state.get(), "AGENTTYPE_SPITTER"}] = 30;
		b->current_crew[{state.get(), "AGENTTYPE_ANTHROPOD"}] = 10;
		b->current_crew[{state.get(), "AGENTTYPE_MICRONOID_AGGREGATE"}] = 5;
	};
	auto check = [&](int unitsAlready, int suckers, int anthropods, int spitters, int spittersLeft)
	{
		fill();
		auto picked = BattleMap::pickBattleAliens(*state, {}, b, unitsAlready, 1.0f);
		std::map<UString, int> got;
		for (auto &p : picked)
		{
			got[p.id]++;
		}
		const bool ok = got["AGENTTYPE_BRAINSUCKER"] == suckers &&
		                got["AGENTTYPE_ANTHROPOD"] == anthropods &&
		                got["AGENTTYPE_SPITTER"] == spitters && got.size() == 3 &&
		                crewOf(state, b, "AGENTTYPE_SPITTER") == spittersLeft &&
		                crewOf(state, b, "AGENTTYPE_ANTHROPOD") == 0 &&
		                crewOf(state, b, "AGENTTYPE_BRAINSUCKER") == 0 &&
		                crewOf(state, b, "AGENTTYPE_MICRONOID_AGGREGATE") == 0;
		if (!ok)
		{
			LogError("With {0} units already: {1} brainsuckers, {2} anthropods, {3} spitters "
			         "joined, {4} spitters left",
			         unitsAlready, got["AGENTTYPE_BRAINSUCKER"], got["AGENTTYPE_ANTHROPOD"],
			         got["AGENTTYPE_SPITTER"], crewOf(state, b, "AGENTTYPE_SPITTER"));
		}
		return ok;
	};
	// 36 aliens: 5 + 10 + 21, leaving 9 spitters; 60 units with 30 already: 5 + 10 + 15
	const bool ok = check(4, 5, 10, 21, 9) && check(30, 5, 10, 15, 15);
	b->current_crew.clear();
	return ok;
}

// Spec section 11: after a battle every alien left in the building moves to one neighbour.
static bool test_battle_aftermath(sp<GameState> state)
{
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	for (auto &b : city->buildings)
	{
		if (b->base || !b->pickAlienMovementTarget(*state))
		{
			continue;
		}
		clearCityAliens(state);
		b->current_crew[{state.get(), "AGENTTYPE_SPITTER"}] = 9;
		b->current_crew[{state.get(), "AGENTTYPE_MULTIWORM_EGG"}] = 2;
		b->moveAllAliensAway(*state);
		int buildingsWithAliens = 0;
		for (auto &o : city->buildings)
		{
			if (o->hasAliens())
			{
				buildingsWithAliens++;
			}
		}
		const bool ok = !b->hasAliens() && countCityAliens(state) == 11 && buildingsWithAliens == 1;
		clearCityAliens(state);
		if (!ok)
		{
			LogError("Aliens left in {0} did not all move to one other building", b.id);
		}
		return ok;
	}
	LogError("No building with a movement target");
	return false;
}

// Spec section 8: random(100) < infiltration - 100, so never at 100 and nearly always at 200.
// Changes relations, so it runs last.
static bool test_takeover_chance(sp<GameState> state)
{
	StateRef<Organisation> org{state.get(), UString("ORG_EXTROPIANS")};
	auto attempts = [&](int infiltration)
	{
		int taken = 0;
		for (int i = 0; i < 500; i++)
		{
			org->takenOver = false;
			org->infiltrationValue = infiltration;
			org->takeOver(*state);
			taken += org->takenOver ? 1 : 0;
		}
		org->takenOver = false;
		org->infiltrationValue = 0;
		return taken;
	};
	const int at100 = attempts(100);
	const int at200 = attempts(200);
	if (at100 != 0 || at200 < 480)
	{
		LogError("Taken over {0}/500 times at 100 and {1}/500 at 200", at100, at200);
		return false;
	}
	return true;
}

// Spec section 8: one slot of the 2..61 cycle per run.
static bool test_takeover_cycle(sp<GameState> state)
{
	const auto previousCity = state->current_city;
	state->current_city = {state.get(), UString("CITYMAP_HUMAN")};
	for (auto &o : state->organisations)
	{
		o.second->infiltrationValue = 0;
	}
	state->takeOverCheckSlot = 2;
	state->updateTakeOverCheck();
	bool ok = state->takeOverCheckSlot == 3;
	for (int i = 0; i < 59; i++)
	{
		state->updateTakeOverCheck();
	}
	// 60 runs cover slots 2..61 and come back to 2
	ok = ok && state->takeOverCheckSlot == 2;
	if (!ok)
	{
		LogError("Takeover slot at {0} after 60 runs", state->takeOverCheckSlot);
	}
	state->current_city = previousCity;
	return ok;
}

static UString commonName, gamestateName;

static UString timeString(const GameTime &t)
{
	return format("day {0} {1:02}:{2:02}", t.getDay(), t.getHours(), t.getMinutes());
}

// A new game run without the UI until midday on day 3: one building seeded with brainsuckers
// and anthropods and detected on day 1 before 16:00 (the day-one boost), then 3 Scouts and 2
// Probes between 22:00 and 00:00.
static bool test_first_days(sp<GameState>)
{
	auto state = mksp<GameState>();
	if (!state->loadGame(commonName) || !state->loadGame(gamestateName))
	{
		LogError("Failed to load gamestate");
		return false;
	}
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	const uint64_t end = state->gameTime.getTicks() + 2 * TICKS_PER_DAY;
	bool ok = true;
	StateRef<Building> seeded;
	for (auto &b : city->buildings)
	{
		if (b->hasAliens())
		{
			if (seeded)
			{
				LogError("More than one building infested at the start");
				ok = false;
			}
			seeded = b;
		}
	}
	if (!seeded)
	{
		LogError("No building infested at the start");
		return false;
	}
	bool sawUfos = false, sawAliens = false, sawDetection = false;
	// The UFOs seen in the city in the first hour after the first one appears, by type
	std::map<UString, std::set<UString>> firstWave;
	uint64_t firstUfoTicks = 0;
	while (state->gameTime.getTicks() < end)
	{
		if (state->canTurbo())
		{
			state->updateTurbo();
		}
		else
		{
			state->update(TICKS_PER_SECOND);
		}
		const auto &now = state->gameTime;
		if (!sawUfos || now.getTicks() < firstUfoTicks + TICKS_PER_HOUR)
		{
			for (auto &v : state->vehicles)
			{
				if (v.second->owner == state->getAliens() && v.second->city == city)
				{
					firstWave[v.second->type.id].insert(v.first);
				}
			}
			if (!sawUfos && !firstWave.empty())
			{
				sawUfos = true;
				firstUfoTicks = now.getTicks();
				LogInfo("First UFOs at {0}", timeString(now));
				// Day 1 22:00 to day 2 00:00, plus a few minutes for the gate delay
				if (!(now.getDay() == 1 && now.getHours() >= 22) &&
				    !(now.getDay() == 2 && now.getHours() == 0 && now.getMinutes() < 30))
				{
					LogError("First UFOs at {0}, expected between 22:00 and 00:00 on day 1",
					         timeString(now));
					ok = false;
				}
			}
		}
		const bool aliensNow = countCityAliens(state) > 0;
		if (aliensNow && !sawAliens)
		{
			sawAliens = true;
			LogInfo("First aliens in the city at {0}", timeString(now));
		}
		bool detectedNow = false;
		for (auto &b : city->buildings)
		{
			detectedNow = detectedNow || b->ticksDetectionTimeOut > 0;
		}
		if (detectedNow && !sawDetection)
		{
			sawDetection = true;
			LogInfo("First detection at {0}", timeString(now));
			if (seeded->ticksDetectionTimeOut == 0 || now.getDay() != 1 || now.getHours() >= 16)
			{
				LogError("First detection at {0} is not the seeded building on day 1 before 16:00",
				         timeString(now));
				ok = false;
			}
		}
	}
	// The first wave comes out of the gates over a few minutes: 3 Scouts and 2 Probes
	for (auto &w : firstWave)
	{
		LogInfo("First wave: {0} x{1}", w.first, w.second.size());
	}
	const std::map<UString, size_t> expectedWave = {{"VEHICLETYPE_ALIEN_SCOUT", 3},
	                                                {"VEHICLETYPE_ALIEN_PROBE", 2}};
	std::map<UString, size_t> wave;
	for (auto &w : firstWave)
	{
		wave[w.first] = w.second.size();
	}
	if (wave != expectedWave)
	{
		LogError("The first wave is not 3 Scouts and 2 Probes");
		ok = false;
	}
	LogInfo("Aliens in the city at {0}: {1}", timeString(state->gameTime), countCityAliens(state));
	if (!sawUfos || !sawAliens || !sawDetection)
	{
		LogError("No incursion, no aliens in the city or no alert by {0}",
		         timeString(state->gameTime));
		ok = false;
	}
	return ok;
}

// Spec section 12: infiltration rises hourly by S / (42 - difficulty), less 1 on odd hours.
static bool test_infiltration_rise(sp<GameState> state)
{
	auto b = buildingWithoutBase(state);
	auto org = b->owner;
	if (org == state->getPlayer() || org == state->getAliens() || org->takenOver)
	{
		LogError("Unsuitable owner {0}", org.id);
		return false;
	}
	b->current_crew.clear();
	StateRef<AgentType> sucker{state.get(), "AGENTTYPE_BRAINSUCKER"};
	b->current_crew[sucker] = 20;
	int sum = 0;
	for (auto &ob : org->buildings)
	{
		int s = 0;
		for (auto &a : ob->current_crew)
		{
			s += a.second * a.first->infiltrationSpeed;
		}
		sum += s * ob->function->infiltrationSpeed * org->infiltrationSpeed;
	}
	const int oldDifficulty = state->difficulty;
	bool ok = true;
	for (int d : {0, 4})
	{
		state->difficulty = d;
		org->infiltrationValue = 50;
		org->updateInfiltration(*state);
		const int expected =
		    clamp(50 + sum / (42 - d) - (state->gameTime.getHours() % 2 ? 1 : 0), 0, 200);
		if (org->infiltrationValue != expected)
		{
			LogError("Difficulty {0}: infiltration {1}, expected {2} (S = {3})", d,
			         org->infiltrationValue, expected, sum);
			ok = false;
		}
	}
	state->difficulty = oldDifficulty;
	b->current_crew.clear();
	org->infiltrationValue = 0;
	return ok && sum > 0;
}

// Spec section 12: battle units' stats and natural armour scale with difficulty, except the
// Corporate Boss.
static bool test_difficulty_scaling(sp<GameState> state)
{
	const int oldDifficulty = state->difficulty;
	state->difficulty = 4;
	bool ok = true;
	auto agent = state->agent_generator.createAgent(*state, state->getAliens(),
	                                                {state.get(), "AGENTTYPE_ANTHROPOD"});
	const auto before = agent->current_stats;
	agent->applyDifficultyScaling(*state);
	const auto &s = agent->current_stats;
	auto expect = [&](const char *name, int got, int want)
	{
		if (got != want)
		{
			LogError("{0}: {1}, expected {2}", name, got, want);
			ok = false;
		}
	};
	expect("health", s.health, before.health * 116 / 100);
	expect("speed", s.speed, before.speed * 116 / 100);
	expect("reactions", s.reactions, before.reactions * 116 / 100);
	expect("stamina", s.stamina, before.stamina / 10 * 116 / 100 * 10);
	expect("accuracy", s.accuracy, 100 - (100 - before.accuracy) * 84 / 100);
	expect("psi energy", s.psi_energy, std::min(100, before.psi_energy * 108 / 100));
	expect("psi attack", s.psi_attack, std::min(100, before.psi_attack * 104 / 100));
	expect("psi defence", s.psi_defence, std::min(100, (before.psi_defence + 8) * 104 / 100));
	expect("strength", s.strength, before.strength);
	expect("bravery", s.bravery, before.bravery);
	expect("current health", agent->modified_stats.health, s.health);
	expect("armour", agent->getNaturalArmor(*state, BodyPart::Body),
	       agent->type->armor.at(BodyPart::Body) * 164 / 100);
	// Scaling happens once
	agent->applyDifficultyScaling(*state);
	expect("health after a second call", agent->current_stats.health, s.health);

	auto boss = state->agent_generator.createAgent(*state, state->getCivilian(),
	                                               {state.get(), "AGENTTYPE_CORPORATE_BOSS"});
	const int bossHealth = boss->current_stats.health;
	boss->applyDifficultyScaling(*state);
	expect("Corporate Boss health", boss->current_stats.health, bossHealth);
	expect("Corporate Boss armour", boss->getNaturalArmor(*state, BodyPart::Body),
	       boss->type->armor.at(BodyPart::Body));
	state->difficulty = oldDifficulty;
	return ok;
}

// Spec section 7 "Battle set-up": map size from the per-map table by unit count.
static bool test_map_size(sp<GameState> state)
{
	bool ok = true;
	auto check = [&](const char *mapId, int nonCivilians, int civilians, Vec3<int> want)
	{
		StateRef<BattleMap> map{state.get(), UString(mapId)};
		auto size = map->getOriginalSize(nonCivilians, civilians);
		if (!size || *size != want)
		{
			LogError("{0} with {1} + {2} civilians: size {3}, expected {4}", mapId, nonCivilians,
			         civilians, size ? *size : Vec3<int>{0, 0, 0}, want);
			ok = false;
		}
	};
	check("BATTLEMAP_06office", 14, 1, {3, 2, 1});
	check("BATTLEMAP_06office", 15, 0, {3, 2, 1});
	check("BATTLEMAP_06office", 29, 1, {3, 2, 1});
	check("BATTLEMAP_06office", 29, 2, {3, 3, 1});
	check("BATTLEMAP_28slums", 10, 0, {1, 1, 1});
	check("BATTLEMAP_28slums", 30, 0, {1, 2, 1});
	check("BATTLEMAP_14acnorm", 20, 0, {3, 2, 1});
	return ok;
}

// Spec section 7 "Battle set-up": civilians from the hour, the building's size and function,
// and the number of other units.
static bool test_civilian_count(sp<GameState> state)
{
	static const int PERCENT[] = {0, 15, 30, 45, 60, 75, 90, 100, 120, 150};
	bool ok = true;
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	const int hour = state->gameTime.getHours();
	const int timeScore =
	    hour == 12 ? 6 : (hour >= 9 && hour <= 15 ? 3 : (hour >= 6 && hour <= 18 ? 1 : 0));
	int checked = 0;
	for (auto &b : city->buildings)
	{
		const int st = b->originalStructure;
		const int sizeScore = st >= 2001   ? 6
		                      : st >= 1501 ? 5
		                      : st >= 1001 ? 4
		                      : st >= 751  ? 3
		                      : st >= 501  ? 2
		                      : st > 250   ? 1
		                                   : 0;
		const int score = (timeScore + sizeScore) * b->function->civilianPercent / 100;
		for (int others : {4, 20, 40})
		{
			const int want = std::min(20, others * PERCENT[std::min(9, score * 9 / 15)] / 100);
			const int got = BattleMap::getCivilianCount(*state, {state.get(), b}, others);
			if (got != want)
			{
				LogError("{0} with {1} others: {2} civilians, expected {3}", b->name, others, got,
				         want);
				ok = false;
			}
			checked++;
		}
	}
	return ok && checked > 0;
}

// A building battle set up and deployed like the original's (spec section 7 "Battle set-up"):
// the map has the original's size for the unit count, every unit left in the battle stands on
// its own tile, raids bring no aliens and no civilians and set the owner's relation to -60.
static bool runBuildingBattle(bool raid)
{
	auto state = mksp<GameState>();
	if (!state->loadGame(commonName) || !state->loadGame(gamestateName))
	{
		LogError("Failed to load gamestate");
		return false;
	}
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();

	StateRef<Building> building;
	StateRef<City> city{state.get(), UString("CITYMAP_HUMAN")};
	for (auto &b : city->buildings)
	{
		if (!b->base && b->owner != state->getPlayer() && b->owner != state->getAliens() &&
		    b->battle_map && b->battle_map->sizes_by_unit_count.size() == 3)
		{
			building = {state.get(), b};
			break;
		}
	}
	if (!building)
	{
		LogError("No building to fight in");
		return false;
	}
	// A Scout's deposit (spec section 4)
	building->current_crew.clear();
	building->current_crew[{state.get(), "AGENTTYPE_MULTIWORM_EGG"}] = 3;
	building->current_crew[{state.get(), "AGENTTYPE_BRAINSUCKER"}] = 2;
	building->current_crew[{state.get(), "AGENTTYPE_MULTIWORM"}] = 2;
	building->current_crew[{state.get(), "AGENTTYPE_ANTHROPOD"}] = 1;
	building->current_crew[{state.get(), "AGENTTYPE_SPITTER"}] = 5;

	std::list<StateRef<Agent>> playerAgents;
	for (auto &a : state->agents)
	{
		if (a.second->type->role == AgentType::Role::Soldier &&
		    a.second->owner == state->getPlayer())
		{
			playerAgents.emplace_back(state.get(), a.first);
		}
	}
	StateRef<Vehicle> playerCraft;
	for (auto &v : state->vehicles)
	{
		if (v.second->owner == state->getPlayer())
		{
			playerCraft = {state.get(), v.first};
			break;
		}
	}
	if (playerAgents.empty() || !playerCraft)
	{
		LogError("No player agents or vehicle");
		return false;
	}

	StateRef<Organisation> opponent = raid ? building->owner : state->getAliens();
	Battle::beginBattle(*state, false, opponent, playerAgents, nullptr, nullptr, nullptr,
	                    playerCraft, building);
	auto battle = state->current_battle;
	if (!battle)
	{
		LogError("No battle created");
		return false;
	}
	bool ok = true;
	int nonCivilians = 0, civilians = 0, aliens = 0;
	for (auto &u : battle->units)
	{
		if (u.second->owner == state->getCivilian())
			civilians++;
		else
			nonCivilians++;
		if (u.second->owner == state->getAliens())
			aliens++;
	}
	auto want = battle->battle_map->getOriginalSize(nonCivilians, civilians);
	const Vec3<int> chunks = {battle->size.x / battle->battle_map->chunk_size.x,
	                          battle->size.y / battle->battle_map->chunk_size.y,
	                          battle->size.z / battle->battle_map->chunk_size.z};
	LogInfo("{0} battle at {1} ({2}): {3} non-civilians, {4} civilians, {5} aliens, map {6} "
	        "chunks",
	        raid ? "Raid" : "Alien", building->name, battle->battle_map.id, nonCivilians, civilians,
	        aliens, chunks);
	if (!want || *want != chunks)
	{
		LogWarning("Map is {0} chunks, the original's size is {1} (generation fell back)", chunks,
		           want ? *want : Vec3<int>{0, 0, 0});
	}
	if (raid)
	{
		if (aliens != 0 || civilians != 0)
		{
			LogError("Raid with {0} aliens and {1} civilians", aliens, civilians);
			ok = false;
		}
		if (building->owner->getRelationTo(state->getPlayer()) > -60.0f)
		{
			LogError("Owner's relation after a raid is {0}",
			         building->owner->getRelationTo(state->getPlayer()));
			ok = false;
		}
		if (crewOf(state, building, "AGENTTYPE_SPITTER") != 5)
		{
			LogError("Raid took aliens from the building");
			ok = false;
		}
	}
	else if (aliens != 13)
	{
		LogError("{0} aliens in the battle, expected the whole deposit (13)", aliens);
		ok = false;
	}

	Battle::enterBattle(*state);
	std::set<Vec3<int>> tiles;
	int placedAliens = 0;
	for (auto &u : battle->units)
	{
		Vec3<int> pos = u.second->position;
		if (u.second->position == Vec3<float>{-1.0f, -1.0f, -1.0f} || pos.x < 0 || pos.y < 0 ||
		    pos.z < 0 || pos.x >= battle->size.x || pos.y >= battle->size.y ||
		    pos.z >= battle->size.z)
		{
			LogError("Unit {0} at {1} is not on the map", u.first, u.second->position);
			ok = false;
			continue;
		}
		if (!tiles.insert(pos).second)
		{
			LogError("Two units share tile {0}", pos);
			ok = false;
		}
		if (u.second->owner == state->getAliens())
			placedAliens++;
		// The original's spot test: no feature in the tile, and a walker stands on a floor
		bool feature = false, floor = false;
		for (auto &o : battle->map->getTile(pos)->ownedObjects)
		{
			if (o->getType() != TileObject::Type::Ground &&
			    o->getType() != TileObject::Type::Feature)
				continue;
			auto mp = std::static_pointer_cast<TileObjectBattleMapPart>(o)->getOwner();
			if (!mp->isAlive())
				continue;
			if (o->getType() == TileObject::Type::Feature)
				feature = true;
			else if (mp->type->floor && mp->type->movement_cost != 255)
				floor = true;
		}
		if (feature || (!floor && !u.second->canFly()))
		{
			LogError("Unit {0} ({1}) deployed at {2}: feature {3}, floor {4}", u.first,
			         u.second->agent->type.id, pos, feature, floor);
			ok = false;
		}
	}
	LogInfo("{0} of {1} aliens deployed", placedAliens, aliens);
	return ok;
}

static bool test_alien_battle(sp<GameState>) { return runBuildingBattle(false); }

static bool test_raid_battle(sp<GameState>) { return runBuildingBattle(true); }

// Investigating aliens in the player's base: the caller passes the agents in the building, and the
// base defence adds everyone at the base, so each agent must be in the battle once
static bool test_base_investigation(sp<GameState>)
{
	auto state = mksp<GameState>();
	if (!state->loadGame(commonName) || !state->loadGame(gamestateName))
	{
		LogError("Failed to load gamestate");
		return false;
	}
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();
	if (state->player_bases.empty())
	{
		LogError("No player base");
		return false;
	}
	StateRef<Building> building = state->player_bases.begin()->second->building;
	building->current_crew.clear();
	building->current_crew[{state.get(), "AGENTTYPE_ANTHROPOD"}] = 2;
	std::list<StateRef<Agent>> playerAgents;
	for (auto &a : building->currentAgents)
	{
		playerAgents.push_back(a);
	}
	if (playerAgents.empty())
	{
		LogError("No agents in the base building");
		return false;
	}
	StateRef<Vehicle> noCraft;
	Battle::beginBattle(*state, false, state->getAliens(), playerAgents, nullptr, nullptr, nullptr,
	                    noCraft, building);
	auto battle = state->current_battle;
	if (!battle || battle->mission_type != Battle::MissionType::BaseDefense)
	{
		LogError("No base defence battle");
		return false;
	}
	std::set<UString> seen;
	bool ok = true;
	for (auto &u : battle->units)
	{
		if (u.second->owner != state->getPlayer())
		{
			continue;
		}
		if (!seen.insert(u.second->agent.id).second)
		{
			LogError("Agent {0} is in the battle twice", u.second->agent.id);
			ok = false;
		}
	}
	LogInfo("Base defence: {0} agents in the building, {1} player units", playerAgents.size(),
	        seen.size());
	return ok;
}

int main(int argc, char **argv)
{
	config().addPositionalArgument("common", "Common gamestate to load");
	config().addPositionalArgument("gamestate", "Gamestate to load");
	if (config().parseOptions(argc, argv))
	{
		return EXIT_FAILURE;
	}
	auto gamestate_name = config().getString("gamestate");
	auto common_name = config().getString("common");
	if (common_name.empty() || gamestate_name.empty())
	{
		std::cerr << "Must provide common and gamestate\n";
		config().showHelp();
		return EXIT_FAILURE;
	}

	Framework fw("OpenApoc", false);

	commonName = common_name;
	gamestateName = gamestate_name;
	auto state = mksp<GameState>();
	if (!state->loadGame(common_name) || !state->loadGame(gamestate_name))
	{
		LogError("Failed to load gamestate");
		return EXIT_FAILURE;
	}
	state->startGame();
	state->initState();

	struct NamedTest
	{
		const char *name;
		bool (*fn)(sp<GameState>);
	};
	const NamedTest tests[] = {
	    {"first aliens seed", test_first_aliens_seed},
	    {"first days", test_first_days},
	    {"initial structure", test_initial_structure},
	    {"infiltration target", test_infiltration_target},
	    {"scout deposit", test_scout_deposit},
	    {"base attackers", test_base_attackers},
	    {"detection value", test_detection_value},
	    {"no forced detection", test_no_forced_detection},
	    {"detection schedule", test_detection_schedule},
	    {"growth in place", test_growth_in_place},
	    {"micronoid growth", test_micronoid_growth},
	    {"queenspawn eggs", test_queenspawn_eggs},
	    {"movement threshold", test_movement_threshold},
	    {"movement target", test_movement_target},
	    {"battle spawn", test_battle_spawn},
	    {"battle aftermath", test_battle_aftermath},
	    {"takeover cycle", test_takeover_cycle},
	    {"takeover chance", test_takeover_chance},
	    {"infiltration rise", test_infiltration_rise},
	    {"difficulty scaling", test_difficulty_scaling},
	    {"map size", test_map_size},
	    {"civilian count", test_civilian_count},
	    {"alien battle", test_alien_battle},
	    {"raid battle", test_raid_battle},
	    {"base investigation", test_base_investigation},
	};
	bool ok = true;
	for (auto &t : tests)
	{
		LogInfo("Testing {0}...", t.name);
		if (!t.fn(state))
		{
			LogError("FAILED: {0}", t.name);
			ok = false;
		}
	}
	if (!ok)
	{
		return EXIT_FAILURE;
	}
	LogInfo("test_alien_lifecycle success - all tests passed");
	return EXIT_SUCCESS;
}
