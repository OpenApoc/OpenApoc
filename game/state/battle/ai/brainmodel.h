#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace OpenApoc
{

// The original game's learned battle AI model (doc/battle-ai-spec.md, section 3).
//
// A net per action scores a situation (up to 25 integer inputs) with one class block per
// outcome class (class = 3 x row + outcome, outcome 0 bad, 1 even, 2 good). Each block holds,
// per input, a range and 10 bins of normal scores, an out-of-range penalty and an inverted
// correlation matrix.

static constexpr int BRAIN_MAX_INPUTS = 25;
static constexpr int BRAIN_MAX_CLASSES = 6;
static constexpr int BRAIN_BINS = 10;
static constexpr int BRAIN_MAX_NETS = 25;

// One graded decision: what a net saw, and how the order turned out
class BrainExperience
{
  public:
	int net = 0;
	int inputCount = 0;
	std::array<int, BRAIN_MAX_INPUTS> inputs = {};
	int outcomeClass = 0;
};

class BrainModel
{
  public:
	class ClassBlock
	{
	  public:
		bool present = false;
		std::array<float, BRAIN_MAX_INPUTS> min = {};
		std::array<float, BRAIN_MAX_INPUTS> range = {};
		std::array<std::array<float, BRAIN_BINS>, BRAIN_MAX_INPUTS> bins = {};
		float penalty = 0.0f;
		std::array<float, BRAIN_MAX_INPUTS * BRAIN_MAX_INPUTS> matrix = {};

		// Normal score of input i for value x (penalty outside the range)
		float score(int i, int x) const;
	};
	class Net
	{
	  public:
		int id = 0;
		int inputCount = 0;
		int classCount = 0;
		std::array<ClassBlock, BRAIN_MAX_CLASSES> classes;
	};

	std::vector<Net> nets;

	// Load a model in the original's BRAIN.DAT layout; false if the data does not fit
	bool loadBrainFile(const std::vector<uint8_t> &data);
	// Rebuild the model from experiences, oldest first, the way the original does at battle end
	void rebuild(const std::vector<BrainExperience> &records);
	// Expected outcome (0..2) of a situation for the classes of one row; 0 if nothing is known
	float value(int netId, int row, const std::array<int, BRAIN_MAX_INPUTS> &inputs) const;
	const Net *findNet(int id) const;

	// Parse experiences in the original's EXPERIEN.DAT layout (114-byte records)
	static std::vector<BrainExperience> parseExperienceFile(const std::vector<uint8_t> &data);
	// Inverse of the standard normal distribution, computed like the original (Newton steps)
	static float probit(float p);
};

} // namespace OpenApoc
