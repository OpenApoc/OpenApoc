// Checks OpenApoc's battle AI against doc/battle-ai-spec.md (behaviour of the original game).

#include "framework/configfile.h"
#include "framework/data.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "game/state/battle/ai/brainmodel.h"
#include "game/state/gamestate.h"
#include <cmath>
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
	    {"probit", test_probit},
	    {"factory model", test_factory_model},
	    {"rebuild", test_rebuild},
	};
	int failed = 0;
	for (auto &t : tests)
	{
		const bool ok = t.fn(state);
		LogInfo("{0}: {1}", t.name, ok ? "passed" : "FAILED");
		if (!ok)
		{
			failed++;
		}
	}
	return failed ? EXIT_FAILURE : EXIT_SUCCESS;
}
