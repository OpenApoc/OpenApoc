// Checks OpenApoc's battle AI against doc/battle-ai-spec.md (behaviour of the original game).

#include "framework/configfile.h"
#include "framework/data.h"
#include "framework/filesystem.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "framework/options.h"
#include "game/state/battle/ai/battleaioriginal.h"
#include "game/state/battle/ai/brainmodel.h"
#include "game/state/battle/battle.h"
#include "game/state/battle/battleunit.h"
#include "game/state/city/building.h"
#include "game/state/city/city.h"
#include "game/state/city/vehicle.h"
#include "game/state/gamestate.h"
#include "game/state/rules/agenttype.h"
#include "game/state/rules/battle/battlemap.h"
#include "game/state/shared/aequipment.h"
#include "game/state/shared/agent.h"
#include "game/state/shared/organisation.h"
#include <cmath>
#include <glm/glm.hpp>
#include <iostream>

using namespace OpenApoc;

static std::vector<uint8_t> readCdFile(const UString &path)
{
	auto file = fw().data->fs.open(path);
	if (!file)
	{
		return {};
	}
	auto size = file.size();
	auto data = file.readAll();
	return std::vector<uint8_t>(data.get(), data.get() + size);
}

static bool near(float a, float b, float tolerance = 1e-4f)
{
	return std::fabs(a - b) <= tolerance * std::max(1.0f, std::fabs(b));
}

// Spec 3: probit is the inverse of the normal distribution, to the original's tolerance
static bool test_probit(sp<GameState>)
{
	const float cases[][2] = {{0.5f, 0.0f}, {0.975f, 1.96f}, {0.025f, -1.96f}, {0.005f, -2.5758f}};
	for (auto &c : cases)
	{
		const float z = BrainModel::probit(c[0]);
		if (std::fabs(z - c[1]) > 0.02f)
		{
			LogError("probit({0}) = {1}, expected about {2}", c[0], z, c[1]);
			return false;
		}
	}
	return true;
}

// Spec 1, 3: the factory model loads with the 23 nets of the original
static bool test_factory_model(sp<GameState>)
{
	BrainModel model;
	if (!model.loadBrainFile(readCdFile("xcom3/tacdata/brain0.dat")))
	{
		LogError("BRAIN0.DAT did not load");
		return false;
	}
	int squadNets = 0, unitNets = 0;
	for (auto &n : model.nets)
	{
		if (n.id >= 1 && n.id <= 11)
		{
			squadNets++;
		}
		if (n.id >= 101 && n.id <= 112)
		{
			unitNets++;
		}
	}
	if (squadNets != 11 || unitNets != 12)
	{
		LogError("BRAIN0.DAT has {0} squad nets and {1} unit nets", squadNets, unitNets);
		return false;
	}
	auto net = model.findNet(1);
	if (!net || net->inputCount != 9 || model.findNet(2)->inputCount != 17 ||
	    model.findNet(8)->inputCount != 12 || model.findNet(9)->inputCount != 16 ||
	    model.findNet(11)->inputCount != 9 || model.findNet(101)->inputCount != 25)
	{
		LogError("BRAIN0.DAT input counts differ from the spec");
		return false;
	}
	return true;
}

// Spec 3: rebuilding from EXPER0.DAT gives what the reference tool (brain_rebuild.py) gives
static bool test_rebuild(sp<GameState>)
{
	auto records = BrainModel::parseExperienceFile(readCdFile("xcom3/tacdata/exper0.dat"));
	if (records.size() != 7884)
	{
		LogError("EXPER0.DAT gave {0} records, expected 7884", records.size());
		return false;
	}
	BrainModel model;
	model.rebuild(records);
	if (model.nets.size() != 23 || model.nets[0].id != 101 || model.nets[1].id != 108 ||
	    model.nets[2].id != 1)
	{
		LogError("Rebuilt nets are not in order of first appearance");
		return false;
	}
	// Reference values from doc/reverse-engineering/tools/brain_rebuild.py (class 1)
	struct Expected
	{
		int net;
		float min, range, bin0, bin9, penalty, m01;
	};
	const Expected expected[] = {
	    {101, -0.5f, 2.0f, -1.0586444f, 0.37152332f, 2.5758290f, 0.090330623f},
	    {108, -0.5f, 2.0f, -0.99870223f, 0.40962607f, 0.96739554f, 0.024959430f},
	    {1, 0.5f, 5.0f, -2.0809925f, 1.7513568f, 2.5758290f, 0.0f},
	};
	for (auto &e : expected)
	{
		auto &cl = model.findNet(e.net)->classes[1];
		if (!near(cl.min[0], e.min) || !near(cl.range[0], e.range) ||
		    !near(cl.bins[0][0], e.bin0) || !near(cl.bins[0][9], e.bin9) ||
		    !near(cl.penalty, e.penalty) || !near(cl.matrix[1], e.m01, 1e-3f))
		{
			LogError("Net {0} class 1 differs: min {1} range {2} bins {3} {4} penalty {5} m01 {6}",
			         e.net, cl.min[0], cl.range[0], cl.bins[0][0], cl.bins[0][9], cl.penalty,
			         cl.matrix[1]);
			return false;
		}
	}
	// Values are expected outcomes
	for (size_t i = 0; i < records.size(); i += 97)
	{
		const float v = model.value(records[i].net, records[i].outcomeClass / 3, records[i].inputs);
		if (!(v >= 0.0f && v <= 2.0f))
		{
			LogError("Value {0} out of 0..2", v);
			return false;
		}
	}
	return true;
}

// Damaged records in the experience file (it can be edited or shared) are skipped
static bool test_damaged_experiences(sp<GameState> state)
{
	const UString saved = state->battleAIExperience;
	state->battleAIExperience = "101 1 1 5;101 1 6 5;101 1 -1 5;101 1 1000000 5;101 1 5 5";
	auto records = BattleAIOriginal::readExperiences(*state);
	state->battleAIExperience = saved;
	if (records.size() != 2 || records[0].outcomeClass != 1 || records[1].outcomeClass != 5)
	{
		LogError("Read {0} experience records, expected the 2 valid ones", records.size());
		return false;
	}
	BrainModel model;
	model.rebuild(records);
	return true;
}

// Spec 4..7: an alien raid with civilians runs; the squad and unit layers make decisions, units
// move, orders are graded and the model is rebuilt at the end
static bool runBattle(sp<GameState> state, bool turnBased)
{
	StateRef<Building> building;
	for (auto &c : state->cities)
	{
		for (auto &b : c.second->buildings)
		{
			if (!b->base && b->battle_map && !building)
			{
				building = b;
			}
		}
	}
	std::list<StateRef<Agent>> agents;
	for (auto &a : state->agents)
	{
		if (a.second->type->role == AgentType::Role::Soldier &&
		    a.second->owner == state->getPlayer())
		{
			agents.emplace_back(state.get(), a.first);
		}
	}
	StateRef<Vehicle> craft;
	for (auto &v : state->vehicles)
	{
		if (v.second->owner == state->getPlayer() && !craft)
		{
			craft = {state.get(), v.first};
		}
	}
	if (!building || agents.empty() || !craft)
	{
		LogError("No building, agents or craft for the battle");
		return false;
	}
	std::map<StateRef<AgentType>, int> aliens = {{{state.get(), "AGENTTYPE_BRAINSUCKER"}, 3},
	                                             {{state.get(), "AGENTTYPE_ANTHROPOD"}, 4},
	                                             {{state.get(), "AGENTTYPE_SPITTER"}, 2}};
	const int guards = 0, civilians = 6;
	Battle::beginBattle(*state, false, state->getAliens(), agents, &aliens, &guards, &civilians,
	                    craft, building);
	if (!state->current_battle)
	{
		LogError("Battle did not start");
		return false;
	}
	if (turnBased)
	{
		state->current_battle->setMode(Battle::Mode::TurnBased);
	}
	Battle::enterBattle(*state);
	auto battle = state->current_battle;
	// Spec 8: a cloaking field carried in the backpack is moved into a hand (checked in real time;
	// a short turn-based battle gives the item layer few turns, which other items may win)
	sp<AEquipment> field;
	StateRef<Agent> fieldOwner;
	for (auto &u : battle->units)
	{
		if (!field && u.second->owner == state->getAliens() &&
		    u.second->agent->type.id == "AGENTTYPE_ANTHROPOD")
		{
			fieldOwner = u.second->agent;
			field = u.second->agent->addEquipmentByType(
			    *state, {state.get(), "AEQUIPMENTTYPE_PERSONAL_CLOAKING_FIELD"},
			    EquipmentSlotType::General, true);
		}
	}
	bool fieldInHand = false;
	int playerTurns = 0;
	std::map<UString, Vec3<float>> start;
	for (auto &u : battle->units)
	{
		start[u.first] = u.second->position;
	}
	const size_t experienceBefore = state->battleAIExperience.size();
	// Turn-based counts idle time in updates, so step it in small increments; the player passes
	// at once, interrupts included
	const unsigned step = turnBased ? BattleAIOriginal::OG_TICK : TICKS_PER_SECOND;
	const int steps = 240 * TICKS_PER_SECOND / step;
	for (int i = 0; i < steps; i++)
	{
		state->gameTime.addTicks(step);
		battle->update(*state, step);
		if (field && field->ownerAgent == fieldOwner &&
		    (fieldOwner->leftHandItem == field || fieldOwner->rightHandItem == field))
		{
			fieldInHand = true;
		}
		if (!turnBased)
		{
			continue;
		}
		bool playerInterrupt = !battle->interruptUnits.empty();
		for (auto &e : battle->interruptUnits)
		{
			playerInterrupt = playerInterrupt && e.first->owner == state->getPlayer();
		}
		if (playerInterrupt)
		{
			battle->interruptUnits.clear();
		}
		if (battle->currentActiveOrganisation == state->getPlayer())
		{
			playerTurns++;
			battle->endTurn(*state);
		}
	}
	auto &ai = *battle->originalAI;
	int moved = 0, aiUnits = 0;
	for (auto &u : battle->units)
	{
		if (u.second->owner == state->getPlayer())
		{
			continue;
		}
		aiUnits++;
		if (glm::distance(start[u.first], u.second->position) > 2.0f)
		{
			moved++;
		}
	}
	printf("Cloaking field of %s: %s\n", fieldOwner ? fieldOwner.id.c_str() : "nobody",
	       fieldInHand ? "taken in hand" : "never in its owner's hand");
	printf("Battle (%s): %d squad decisions, %d unit decisions, %d graded, %d item actions, %d psi "
	       "attacks, %d of %d AI units moved, %d player turns\n",
	       turnBased ? "turn-based" : "real time", ai.squadDecisions, ai.unitDecisions,
	       ai.experiencesGraded, ai.itemActions, ai.psiAttacks, moved, aiUnits, playerTurns);
	// Spec 8: the item layer acts in the real-time raid (a short turn-based one may see no contact)
	bool ok = ai.squadDecisions > 0 && moved > 0 && ai.experiencesGraded > 0 &&
	          (turnBased || ai.itemActions > 0) &&
	          state->battleAIExperience.size() > experienceBefore &&
	          (turnBased || (field && fieldInHand));
	ai.battleEnded(*state);
	ok = ok && state->battleAIModelRebuilt;
	// What was learned is kept in the battle AI directory, not in the game: loading it gives
	// back the same experiences and weapon tables
	const auto learnedText = state->battleAIExperience;
	const auto attacker = state->battleAIWeaponTableAttacker;
	const auto victim = state->battleAIWeaponTableVictim;
	state->battleAIExperience.clear();
	state->battleAIModelRebuilt = false;
	state->battleAIWeaponTableAttacker.clear();
	state->battleAIWeaponTableVictim.clear();
	BattleAIOriginal::loadLearningData(*state);
	ok = ok && state->battleAIModelRebuilt && state->battleAIExperience == learnedText &&
	     state->battleAIWeaponTableAttacker == attacker &&
	     state->battleAIWeaponTableVictim == victim;
	// The rebuilt model is built from what the state holds now
	BrainModel model;
	model.rebuild(BattleAIOriginal::readExperiences(*state));
	ok = ok && model.findNet(1) && model.findNet(101);
	// Turn-based: the AI's turns end and the player gets turns again
	ok = ok && (!turnBased || playerTurns > 2);
	state->current_battle.reset();
	return ok;
}

static bool test_battle(sp<GameState> state) { return runBattle(state, false); }
static bool test_battle_turn_based(sp<GameState> state) { return runBattle(state, true); }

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

	// Learning files go to a scratch directory, starting from the factory data
	const fs::path aiDir = fs::temp_directory_path() / "openapoc_test_battle_ai";
	fs::remove_all(aiDir);
	Options::battleAIDirOption.set(aiDir.string());

	auto state = mksp<GameState>();
	if (!state->loadGame(common_name) || !state->loadGame(gamestate_name))
	{
		LogError("Failed to load gamestate");
		return EXIT_FAILURE;
	}
	config().set("OpenApoc.NewFeature.SeedRng", false);
	state->rng.seed(424242ULL);
	state->startGame();
	state->initState();
	state->fillPlayerStartingProperty();
	state->fillOrgStartingProperty();

	struct NamedTest
	{
		const char *name;
		bool (*fn)(sp<GameState>);
	};
	const NamedTest tests[] = {
	    {"probit", test_probit},   {"factory model", test_factory_model},
	    {"rebuild", test_rebuild}, {"damaged experiences", test_damaged_experiences},
	    {"battle", test_battle},   {"battle turn-based", test_battle_turn_based},
	};
	int failed = 0;
	for (auto &t : tests)
	{
		const bool ok = t.fn(state);
		printf("%s: %s\n", t.name, ok ? "passed" : "FAILED");
		if (!ok)
		{
			failed++;
		}
	}
	fs::remove_all(aiDir);
	return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
