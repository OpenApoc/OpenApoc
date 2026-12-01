// Plans and commits the initial facilities using the normal base placement rules.
#include "game/state/city/startingbaselayout.h"
#include "game/state/city/building.h"
#include "game/state/city/facility.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/baselayout.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <random>

namespace OpenApoc
{
namespace
{

// A preview needs a position and type without creating a campaign lab or charging funds.
sp<Facility> previewFacility(StateRef<FacilityType> type, Vec2<int> pos)
{
	auto facility = mksp<Facility>(type);
	facility->pos = pos;
	return facility;
}

struct Placement
{
	Vec2<int> pos;
	uint64_t tiles;
};

// All rooms are square. Same-sized rooms are interchangeable for packing, so
// visit their positions in ascending order to skip permutations of one solution.
using PlacementsBySize = std::array<std::vector<Placement>, Base::SIZE + 1>;
// Fill positions on success, spending one unit of budget per visited search node.
bool packRooms(const std::vector<StateRef<FacilityType>> &rooms, const PlacementsBySize &placements,
               std::vector<Vec2<int>> &positions, uint64_t occupied, size_t index, size_t first,
               unsigned &budget)
{
	if (index == rooms.size())
	{
		return true;
	}
	if (budget == 0)
	{
		return false;
	}
	--budget;
	const int size = rooms[index]->size;
	const bool sameSizeNext = index + 1 < rooms.size() && rooms[index + 1]->size == size;
	const auto &choices = placements[size];
	for (size_t i = first; i < choices.size() && budget > 0; ++i)
	{
		const auto &choice = choices[i];
		if ((choice.tiles & occupied) == 0 &&
		    packRooms(rooms, placements, positions, occupied | choice.tiles, index + 1,
		              sameSizeNext ? i + 1 : 0, budget))
		{
			positions[index] = choice.pos;
			return true;
		}
	}
	return false;
}

} // namespace

StartingBaseLayout::StartingBaseLayout(const GameState &state, const BaseLayout &layout)
    : state(state), layout(layout), preview(layout), remaining(state.initial_facilities)
{
	StateRef<FacilityType> lift{&state, Base::ACCESS_LIFT_ID};
	if (preview.canBuildFacility(lift, layout.baseLift, true) != Base::BuildError::NoError)
	{
		LogWarning("Starting base layout has an invalid access lift at {0}", layout.baseLift);
		return;
	}
	preview.facilities.push_back(previewFacility(lift, layout.baseLift));
	unsigned freeTiles = 0;
	for (const auto &column : preview.corridors)
	{
		freeTiles += static_cast<unsigned>(std::count(column.begin(), column.end(), true));
	}
	freeTiles -= lift->size * lift->size;
	for (const auto &[id, count] : remaining)
	{
		if (count == 0)
		{
			continue;
		}
		StateRef<FacilityType> type{&state, id};
		if (!type || type->size < 1 || type->size > Base::SIZE ||
		    count > freeTiles / (type->size * type->size))
		{
			return;
		}
		freeTiles -= count * type->size * type->size;
	}
	valid = true;
}

std::vector<StateRef<FacilityType>> StartingBaseLayout::rooms() const
{
	std::vector<StateRef<FacilityType>> result;
	for (const auto &[id, count] : remaining)
	{
		result.insert(result.end(), count, StateRef<FacilityType>{&state, id});
	}
	return result;
}

bool StartingBaseLayout::canPlace(StateRef<FacilityType> type, Vec2<int> pos) const
{
	auto it = remaining.find(type.id);
	return valid && it != remaining.end() && it->second > 0 &&
	       preview.canBuildFacility(type, pos, true) == Base::BuildError::NoError;
}

bool StartingBaseLayout::place(StateRef<FacilityType> type, Vec2<int> pos)
{
	if (!canPlace(type, pos))
	{
		return false;
	}
	preview.facilities.push_back(previewFacility(type, pos));
	--remaining.at(type.id);
	return true;
}

StateRef<FacilityType> StartingBaseLayout::remove(Vec2<int> pos)
{
	auto facility = preview.getFacility(pos);
	if (!facility || facility == preview.facilities.front())
	{
		return {};
	}
	++remaining.at(facility->type.id);
	preview.facilities.erase(
	    std::find(preview.facilities.begin(), preview.facilities.end(), facility));
	return facility->type;
}

void StartingBaseLayout::reset()
{
	if (!preview.facilities.empty())
	{
		preview.facilities.resize(1);
	}
	remaining = state.initial_facilities;
}

bool StartingBaseLayout::complete() const
{
	return valid && std::all_of(remaining.begin(), remaining.end(),
	                            [](const auto &entry) { return entry.second == 0; });
}

bool StartingBaseLayout::autoPlace()
{
	if (!valid)
	{
		return false;
	}
	reset();
	auto types = rooms();
	std::stable_sort(types.begin(), types.end(),
	                 [](const auto &a, const auto &b) { return a->size > b->size; });
	PlacementsBySize placements;
	static_assert(Base::SIZE * Base::SIZE == 64);
	int previousSize = 0;
	for (const auto &type : types)
	{
		const int size = type->size;
		if (size == previousSize)
		{
			continue;
		}
		previousSize = size;
		for (int y = 0; y < Base::SIZE; ++y)
		{
			for (int x = 0; x < Base::SIZE; ++x)
			{
				const Vec2<int> pos{x, y};
				if (preview.canBuildFacility(type, pos, true) != Base::BuildError::NoError)
				{
					continue;
				}
				uint64_t tiles = 0;
				for (int dy = 0; dy < size; ++dy)
				{
					for (int dx = 0; dx < size; ++dx)
					{
						tiles |= uint64_t{1} << ((y + dy) * Base::SIZE + x + dx);
					}
				}
				placements[size].push_back({pos, tiles});
			}
		}
	}
	std::vector<Vec2<int>> positions(types.size());
	unsigned searchBudget = 100000;
	if (!packRooms(types, placements, positions, 0, 0, 0, searchBudget))
	{
		if (searchBudget == 0)
		{
			LogWarning("Starting base layout search reached its limit");
		}
		return false;
	}
	for (size_t i = 0; i < types.size(); ++i)
	{
		if (!place(types[i], positions[i]))
		{
			reset();
			return false;
		}
	}
	return complete();
}

bool StartingBaseLayout::randomPlace(GameState &state)
{
	if (!valid)
	{
		return false;
	}
	reset();
	const auto types = rooms();
	// Preserve the original room order, position order and RNG draws on successful
	// random starts. A pathological mod can no longer force an endless retry.
	for (int attempt = 0; attempt < 100; ++attempt)
	{
		reset();
		for (const auto &type : types)
		{
			std::vector<Vec2<int>> choices;
			for (int y = 0; y < Base::SIZE; ++y)
			{
				for (int x = 0; x < Base::SIZE; ++x)
				{
					if (canPlace(type, {x, y}))
					{
						choices.push_back({x, y});
					}
				}
			}
			if (choices.empty())
			{
				break;
			}
			std::uniform_int_distribution<int> pick(0, static_cast<int>(choices.size()) - 1);
			place(type, choices[pick(state.rng)]);
		}
		if (complete())
		{
			return true;
		}
	}
	return autoPlace();
}

bool StartingBaseLayout::applyTo(GameState &state, Base &base) const
{
	if (!complete() || &state != &this->state || !base.building ||
	    base.building->base_layout.getSp().get() != &layout || base.facilities.size() != 1 ||
	    base.facilities.front()->type != preview.facilities.front()->type ||
	    base.facilities.front()->pos != layout.baseLift || base.corridors != preview.corridors)
	{
		return false;
	}
	// Keep facility and lab order stable regardless of how the player placed rooms.
	auto facilities = preview.facilities;
	std::stable_sort(facilities.begin() + 1, facilities.end(),
	                 [](const auto &a, const auto &b) { return a->type.id < b->type.id; });
	for (auto it = facilities.begin() + 1; it != facilities.end(); ++it)
	{
		base.buildFacility(state, (*it)->type, (*it)->pos, true);
	}
	return true;
}

sp<Base> StartingBaseLayout::build(GameState &state, StateRef<Building> building) const
{
	if (!complete() || &state != &this->state || !building ||
	    building->base_layout.getSp().get() != &layout)
	{
		return nullptr;
	}
	auto base = mksp<Base>(state, building);
	return applyTo(state, *base) ? base : nullptr;
}

} // namespace OpenApoc
