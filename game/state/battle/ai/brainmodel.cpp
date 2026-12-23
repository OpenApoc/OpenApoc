#include "game/state/battle/ai/brainmodel.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace OpenApoc
{

namespace
{
// BRAIN.DAT layout: 25 nets; each net is id, input count, class count (int32) and 6 class blocks
constexpr size_t NET_SIZE = 0x56DC;
constexpr size_t CLASS_SIZE = 0xE78;
constexpr size_t CLASS_PENALTY = 0x4B0;
constexpr size_t CLASS_MATRIX = 0x4B4;
// EXPERIEN.DAT layout: 114-byte records
constexpr size_t EXPERIENCE_SIZE = 114;
// Weight decay per record of age (spec 3)
constexpr double DECAY = 0.0004;

int32_t readInt(const std::vector<uint8_t> &data, size_t offset)
{
	int32_t v;
	std::memcpy(&v, data.data() + offset, sizeof(v));
	return v;
}

float readFloat(const std::vector<uint8_t> &data, size_t offset)
{
	float v;
	std::memcpy(&v, data.data() + offset, sizeof(v));
	return v;
}

// Bin of a value: truncated toward zero, like the original's rounding helper
int binOf(float min, float range, int x)
{
	if (range == 0.0f)
	{
		return 0;
	}
	const float b = (float)(((float)x - min) / range * 10.0f);
	if (!std::isfinite(b))
	{
		return b < 0 ? -1 : BRAIN_BINS;
	}
	if (b <= -2147483648.0f)
	{
		return -1;
	}
	if (b >= 2147483647.0f)
	{
		return BRAIN_BINS;
	}
	return (int)b;
}

// erfc(t) x exp(t^2), Chebyshev fit from Numerical Recipes (t >= 0)
double erfcScaled(double t)
{
	const double r = 1.0 / (1.0 + 0.5 * t);
	const double p =
	    -1.26551223 +
	    r * (1.00002368 +
	         r * (0.37409196 +
	              r * (0.09678418 +
	                   r * (-0.18628806 +
	                        r * (0.27886807 +
	                             r * (-1.13520398 +
	                                  r * (1.48851587 + r * (-0.82215223 + r * 0.17087277))))))));
	return r * std::exp(p);
}

// In-place inverse of an n x n matrix (Gauss-Jordan); a singular matrix is left as it is
void invert(std::array<float, BRAIN_MAX_INPUTS * BRAIN_MAX_INPUTS> &m)
{
	constexpr int n = BRAIN_MAX_INPUTS;
	std::array<std::array<double, 2 * n>, n> a;
	for (int i = 0; i < n; i++)
	{
		for (int j = 0; j < n; j++)
		{
			a[i][j] = m[i * n + j];
			a[i][n + j] = i == j ? 1.0 : 0.0;
		}
	}
	for (int c = 0; c < n; c++)
	{
		int pivot = c;
		for (int r = c + 1; r < n; r++)
		{
			if (std::fabs(a[r][c]) > std::fabs(a[pivot][c]))
			{
				pivot = r;
			}
		}
		if (std::fabs(a[pivot][c]) < 1e-12)
		{
			return;
		}
		std::swap(a[c], a[pivot]);
		const double k = a[c][c];
		for (auto &x : a[c])
		{
			x /= k;
		}
		for (int r = 0; r < n; r++)
		{
			if (r == c || a[r][c] == 0.0)
			{
				continue;
			}
			const double f = a[r][c];
			for (int j = 0; j < 2 * n; j++)
			{
				a[r][j] -= f * a[c][j];
			}
		}
	}
	for (int i = 0; i < n; i++)
	{
		for (int j = 0; j < n; j++)
		{
			m[i * n + j] = (float)a[i][n + j];
		}
	}
}
} // namespace

float BrainModel::ClassBlock::score(int i, int x) const
{
	const int b = binOf(min[i], range[i], x);
	if (b < 0)
	{
		return -penalty;
	}
	if (b >= BRAIN_BINS)
	{
		return penalty;
	}
	return bins[i][b];
}

float BrainModel::probit(float p)
{
	if (p < 1e-6f || p > 0.999999f)
	{
		return 0.0f;
	}
	float z = 0.0f;
	for (int iteration = 0; iteration < 100; iteration++)
	{
		const double t = std::fabs(z * 0.707106781);
		const float a = (float)erfcScaled(t);
		const double e = std::exp(t * t);
		const double residual = z < 0 ? e * -2.0 * p + a : (1.0 - p) * e * 2.0 - a;
		const double step = residual * -1.25331414;
		z = (float)(z + step);
		if (std::fabs(step) <= 0.01)
		{
			break;
		}
	}
	return z;
}

const BrainModel::Net *BrainModel::findNet(int id) const
{
	for (auto &n : nets)
	{
		if (n.id == id)
		{
			return &n;
		}
	}
	return nullptr;
}

bool BrainModel::loadBrainFile(const std::vector<uint8_t> &data)
{
	if (data.size() < NET_SIZE * BRAIN_MAX_NETS)
	{
		return false;
	}
	nets.clear();
	for (int k = 0; k < BRAIN_MAX_NETS; k++)
	{
		const size_t base = k * NET_SIZE;
		Net net;
		net.id = readInt(data, base);
		net.inputCount = std::clamp((int)readInt(data, base + 4), 0, BRAIN_MAX_INPUTS);
		net.classCount = std::clamp((int)readInt(data, base + 8), 0, BRAIN_MAX_CLASSES);
		if (net.id == 0)
		{
			continue;
		}
		for (int c = 0; c < net.classCount; c++)
		{
			auto &cl = net.classes[c];
			const size_t cb = base + 12 + c * CLASS_SIZE;
			for (int i = 0; i < BRAIN_MAX_INPUTS; i++)
			{
				cl.min[i] = readFloat(data, cb + i * 0x30);
				cl.range[i] = readFloat(data, cb + i * 0x30 + 4);
				for (int b = 0; b < BRAIN_BINS; b++)
				{
					cl.bins[i][b] = readFloat(data, cb + i * 0x30 + 8 + b * 4);
				}
				if (i < net.inputCount && cl.range[i] != 0.0f)
				{
					cl.present = true;
				}
			}
			cl.penalty = readFloat(data, cb + CLASS_PENALTY);
			for (int i = 0; i < BRAIN_MAX_INPUTS * BRAIN_MAX_INPUTS; i++)
			{
				cl.matrix[i] = readFloat(data, cb + CLASS_MATRIX + i * 4);
			}
		}
		nets.push_back(net);
	}
	return true;
}

std::vector<BrainExperience> BrainModel::parseExperienceFile(const std::vector<uint8_t> &data)
{
	std::vector<BrainExperience> out;
	for (size_t base = 0; base + EXPERIENCE_SIZE <= data.size(); base += EXPERIENCE_SIZE)
	{
		BrainExperience e;
		e.net = readInt(data, base + 2);
		e.inputCount = std::clamp((int)readInt(data, base + 6), 0, BRAIN_MAX_INPUTS);
		for (int i = 0; i < BRAIN_MAX_INPUTS; i++)
		{
			e.inputs[i] = readInt(data, base + 10 + i * 4);
		}
		e.outcomeClass = readInt(data, base + 110);
		if (e.outcomeClass < 0 || e.outcomeClass >= BRAIN_MAX_CLASSES)
		{
			continue;
		}
		out.push_back(e);
	}
	return out;
}

void BrainModel::rebuild(const std::vector<BrainExperience> &records)
{
	nets.clear();
	std::map<int, int> index;
	std::vector<std::array<int, BRAIN_MAX_CLASSES>> counts;
	std::vector<std::array<int, BRAIN_MAX_CLASSES>> seen;
	std::vector<std::array<float, BRAIN_MAX_CLASSES>> totalWeight;

	// Nets in order of first appearance; class counts; initial ranges
	for (auto &r : records)
	{
		if (index.find(r.net) == index.end())
		{
			index[r.net] = (int)nets.size();
			Net net;
			net.id = r.net;
			net.inputCount = r.inputCount;
			nets.push_back(net);
			counts.push_back({});
			seen.push_back({});
			totalWeight.push_back({});
		}
		const int k = index[r.net];
		auto &net = nets[k];
		net.classCount = std::max(net.classCount, r.outcomeClass + 1);
		auto &cl = net.classes[r.outcomeClass];
		if (counts[k][r.outcomeClass] == 0)
		{
			cl.present = true;
			cl.min.fill(1e10f);
			cl.range.fill(-2e10f);
		}
		counts[k][r.outcomeClass]++;
	}

	// Ranges: every record of a class below 100 records, else a regular sample of 100 x k
	for (auto &r : records)
	{
		const int k = index[r.net];
		auto &net = nets[k];
		const int c = r.outcomeClass;
		const int count = counts[k][c];
		const int idx = seen[k][c]++;
		bool use = count < 100;
		if (!use)
		{
			const int step = count / 100;
			use = idx < step * 100 && idx % step == 0;
		}
		if (!use)
		{
			continue;
		}
		auto &cl = net.classes[c];
		for (int i = 0; i < net.inputCount; i++)
		{
			const float hi =
			    std::max((float)(cl.min[i] + cl.range[i]), (float)(r.inputs[i] + 0.5f));
			const float lo = std::min(cl.min[i], (float)(r.inputs[i] - 0.5f));
			cl.min[i] = lo;
			cl.range[i] = (float)(hi - lo);
		}
	}

	// Histograms, weighted by age
	const int total = (int)records.size();
	for (int n = 0; n < total; n++)
	{
		auto &r = records[n];
		const int k = index[r.net];
		auto &net = nets[k];
		auto &cl = net.classes[r.outcomeClass];
		const float w = (float)std::exp(-(double)(total - 1 - n) * DECAY);
		for (int i = 0; i < net.inputCount; i++)
		{
			const int b = std::clamp(binOf(cl.min[i], cl.range[i], r.inputs[i]), 0, BRAIN_BINS - 1);
			cl.bins[i][b] = (float)(cl.bins[i][b] + w);
		}
		totalWeight[k][r.outcomeClass] = (float)(totalWeight[k][r.outcomeClass] + w);
	}

	// Bins to normal scores; penalty from the record count
	for (size_t k = 0; k < nets.size(); k++)
	{
		auto &net = nets[k];
		for (int c = 0; c < net.classCount; c++)
		{
			if (counts[k][c] <= 0)
			{
				continue;
			}
			auto &cl = net.classes[c];
			for (int i = 0; i < net.inputCount; i++)
			{
				auto &b = cl.bins[i];
				float sum = 0.0f;
				for (auto v : b)
				{
					sum = (float)(sum + v);
				}
				float cum = 0.0f;
				int first = 0, last = BRAIN_BINS - 1;
				for (int j = 0; j < BRAIN_BINS; j++)
				{
					const float v = b[j];
					if (v != 0.0f)
					{
						if (cum == 0.0f)
						{
							first = j;
						}
						last = j;
					}
					b[j] = probit((float)(((float)(v * 0.5f) + cum) / sum));
					cum = (float)(cum + v);
				}
				for (int j = 0; j < first; j++)
				{
					b[j] = b[first];
				}
				for (int j = last + 1; j < BRAIN_BINS; j++)
				{
					b[j] = b[last];
				}
			}
			cl.penalty = -probit((float)(1.0f / (std::min(counts[k][c], 100) * 2.0f)));
			cl.matrix.fill(0.0f);
			for (int i = 0; i < BRAIN_MAX_INPUTS; i++)
			{
				cl.matrix[i * BRAIN_MAX_INPUTS + i] = 1.0f;
			}
		}
	}

	// Correlation of the normal scores, weighted by age (twice the decay)
	for (int n = 0; n < total; n++)
	{
		auto &r = records[n];
		auto &net = nets[index[r.net]];
		auto &cl = net.classes[r.outcomeClass];
		const float w = (float)std::exp((double)(total - 1 - n) * -2.0 * DECAY);
		std::array<float, BRAIN_MAX_INPUTS> v = {};
		for (int i = 0; i < net.inputCount; i++)
		{
			v[i] = cl.score(i, r.inputs[i]);
		}
		for (int i = 0; i < net.inputCount; i++)
		{
			for (int j = 0; j < net.inputCount; j++)
			{
				if (i != j)
				{
					auto &m = cl.matrix[i * BRAIN_MAX_INPUTS + j];
					m = (float)(m + w * v[i] * v[j]);
				}
			}
		}
	}

	// Normalise and invert
	for (size_t k = 0; k < nets.size(); k++)
	{
		auto &net = nets[k];
		for (int c = 0; c < net.classCount; c++)
		{
			if (counts[k][c] <= 0)
			{
				continue;
			}
			auto &cl = net.classes[c];
			for (int i = 0; i < net.inputCount; i++)
			{
				for (int j = 0; j < net.inputCount; j++)
				{
					if (i != j)
					{
						auto &m = cl.matrix[i * BRAIN_MAX_INPUTS + j];
						m = (float)(m / totalWeight[k][c]);
					}
				}
			}
			invert(cl.matrix);
		}
	}
}

float BrainModel::value(int netId, int row, const std::array<int, BRAIN_MAX_INPUTS> &inputs) const
{
	auto net = findNet(netId);
	if (!net || row < 0 || row > 1)
	{
		return 0.0f;
	}
	double weighted = 0.0, sum = 0.0;
	for (int outcome = 0; outcome < 3; outcome++)
	{
		const int c = row * 3 + outcome;
		if (c >= net->classCount || !net->classes[c].present)
		{
			continue;
		}
		auto &cl = net->classes[c];
		std::array<float, BRAIN_MAX_INPUTS> v = {};
		for (int i = 0; i < net->inputCount; i++)
		{
			v[i] = cl.score(i, inputs[i]);
		}
		double q = 0.0;
		for (int i = 0; i < net->inputCount; i++)
		{
			for (int j = 0; j < net->inputCount; j++)
			{
				q += v[i] * cl.matrix[i * BRAIN_MAX_INPUTS + j] * v[j];
			}
		}
		const double w = std::exp(-0.5 * q);
		weighted += outcome * w;
		sum += w;
	}
	if (!(sum > 0.0))
	{
		return 0.0f;
	}
	return (float)(weighted / sum);
}

} // namespace OpenApoc
