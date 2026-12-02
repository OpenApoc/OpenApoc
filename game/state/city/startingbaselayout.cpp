#include "game/state/city/startingbaselayout.h"
#include "game/state/city/base.h"
#include "game/state/gamestate.h"
#include "game/state/rules/city/baselayout.h"
#include <algorithm>
#include <array>

namespace OpenApoc
{
namespace
{

uint64_t roomTiles(Vec2<int> pos, int size)
{
	static_assert(Base::SIZE * Base::SIZE == 64);
	uint64_t tiles = 0;
	for (int y = pos.y; y < pos.y + size; ++y)
	{
		for (int x = pos.x; x < pos.x + size; ++x)
		{
			tiles |= uint64_t{1} << (y * Base::SIZE + x);
		}
	}
	return tiles;
}

struct Placement
{
	Vec2<int> pos;
	uint64_t tiles;
};

using PlacementsBySize = std::array<std::vector<Placement>, Base::SIZE + 1>;

// Equal-sized rooms are interchangeable when packing. Skip permutations of one solution.
bool packRooms(const std::vector<int> &sizes, const PlacementsBySize &placements,
               std::vector<Vec2<int>> &positions, uint64_t occupied, size_t index, size_t first,
               unsigned &budget)
{
	if (index == sizes.size())
	{
		return true;
	}
	if (budget == 0)
	{
		return false;
	}
	--budget;
	const int size = sizes[index];
	const bool sameSizeNext = index + 1 < sizes.size() && sizes[index + 1] == size;
	const auto &choices = placements[size];
	for (size_t i = first; i < choices.size() && budget > 0; ++i)
	{
		const auto &choice = choices[i];
		if ((choice.tiles & occupied) == 0 &&
		    packRooms(sizes, placements, positions, occupied | choice.tiles, index + 1,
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
    : corridors(Base::makeCorridors(layout))
{
	const auto lift = state.facility_types.find(Base::ACCESS_LIFT_ID);
	if (lift == state.facility_types.end() || !lift->second || !lift->second->fixed ||
	    !Base::fitsInCorridors(corridors, layout.baseLift, lift->second->size))
	{
		LogError("Invalid starting base access lift at {0}", layout.baseLift);
		return;
	}
	liftTiles = roomTiles(layout.baseLift, lift->second->size);
	occupied = liftTiles;
	unsigned freeTiles = 0;
	for (const auto &column : corridors)
	{
		freeTiles += static_cast<unsigned>(std::count(column.begin(), column.end(), true));
	}
	const unsigned liftArea = lift->second->size * lift->second->size;
	LogAssert(freeTiles >= liftArea);
	freeTiles -= liftArea;
	for (const auto &[id, count] : state.initial_facilities)
	{
		if (count == 0)
		{
			continue;
		}
		const auto type = state.facility_types.find(id);
		if (type == state.facility_types.end() || !type->second || id == Base::ACCESS_LIFT_ID ||
		    type->second->size < 1 || type->second->size > Base::SIZE)
		{
			LogError("Invalid starting facility type {0}", id);
			return;
		}
		const unsigned area = type->second->size * type->second->size;
		if (count > freeTiles / area)
		{
			LogWarning("Starting facility {0} exceeds available base area", id);
			return;
		}
		freeTiles -= count * area;
		rooms.emplace(id, Room{type->second->size, count});
		remaining.emplace(id, count);
	}
	valid = true;
}

bool StartingBaseLayout::canPlace(const UString &id, Vec2<int> pos) const
{
	const auto count = remaining.find(id);
	if (!valid || count == remaining.end() || count->second == 0)
	{
		return false;
	}
	const auto size = rooms.at(id).size;
	return Base::fitsInCorridors(corridors, pos, size) && (occupied & roomTiles(pos, size)) == 0;
}

bool StartingBaseLayout::place(const UString &id, Vec2<int> pos)
{
	if (!canPlace(id, pos))
	{
		return false;
	}
	plan.emplace_back(id, pos);
	occupied |= roomTiles(pos, rooms.at(id).size);
	--remaining.at(id);
	return true;
}

UString StartingBaseLayout::remove(Vec2<int> pos)
{
	for (auto it = plan.begin(); it != plan.end(); ++it)
	{
		const auto &[id, origin] = *it;
		const auto &room = rooms.at(id);
		if (pos.x >= origin.x && pos.x < origin.x + room.size && pos.y >= origin.y &&
		    pos.y < origin.y + room.size)
		{
			auto &count = remaining.at(id);
			LogAssert(count < room.count);
			UString removed = id;
			++count;
			occupied &= ~roomTiles(origin, room.size);
			plan.erase(it);
			return removed;
		}
	}
	return {};
}

void StartingBaseLayout::reset()
{
	plan.clear();
	occupied = liftTiles;
	for (const auto &[id, room] : rooms)
	{
		remaining.at(id) = room.count;
	}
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
	std::vector<UString> types;
	for (const auto &[id, room] : rooms)
	{
		types.insert(types.end(), room.count, id);
	}
	std::stable_sort(types.begin(), types.end(), [&](const auto &a, const auto &b)
	                 { return rooms.at(a).size > rooms.at(b).size; });
	std::vector<int> sizes;
	PlacementsBySize placements;
	int previousSize = 0;
	for (const auto &id : types)
	{
		const int size = rooms.at(id).size;
		sizes.push_back(size);
		if (size == previousSize)
		{
			continue;
		}
		previousSize = size;
		for (int y = 0; y <= Base::SIZE - size; ++y)
		{
			for (int x = 0; x <= Base::SIZE - size; ++x)
			{
				const Vec2<int> pos{x, y};
				const auto occupiedByRoom = roomTiles(pos, size);
				if ((occupiedByRoom & liftTiles) == 0 &&
				    Base::fitsInCorridors(corridors, pos, size))
				{
					placements[size].push_back({pos, occupiedByRoom});
				}
			}
		}
	}
	std::vector<Vec2<int>> positions(types.size());
	unsigned searchBudget = 100000;
	if (!packRooms(sizes, placements, positions, liftTiles, 0, 0, searchBudget))
	{
		if (searchBudget == 0)
		{
			LogWarning("Starting base layout search reached its limit");
		}
		return false;
	}
	reset();
	for (size_t i = 0; i < types.size(); ++i)
	{
		const bool placed = place(types[i], positions[i]);
		LogAssert(placed);
	}
	return complete();
}

} // namespace OpenApoc
