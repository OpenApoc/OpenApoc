#pragma once

#include "library/strings.h"
#include "library/vec.h"
#include <cstdint>
#include <map>
#include <vector>

namespace OpenApoc
{

class BaseLayout;
class GameState;

using StartingBasePlan = std::vector<std::pair<UString, Vec2<int>>>;

class StartingBaseLayout
{
  private:
	struct Room
	{
		int size;
		unsigned count;
	};
	std::vector<std::vector<bool>> corridors;
	std::map<UString, Room> rooms;
	std::map<UString, unsigned> remaining;
	StartingBasePlan plan;
	uint64_t liftTiles = 0;
	uint64_t occupied = 0;
	bool valid = false;

  public:
	StartingBaseLayout(const GameState &state, const BaseLayout &layout);

	const auto &getCorridors() const { return corridors; }
	const auto &getRemaining() const { return remaining; }
	const StartingBasePlan &getPlan() const { return plan; }
	bool isValid() const { return valid; }
	bool canPlace(const UString &id, Vec2<int> pos) const;
	bool place(const UString &id, Vec2<int> pos);
	UString remove(Vec2<int> pos);
	void reset();
	bool complete() const;
	bool autoPlace();
};

} // namespace OpenApoc
