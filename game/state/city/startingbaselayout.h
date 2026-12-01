// Stores a starting base plan and applies it to the campaign after confirmation.
#pragma once

#include "game/state/city/base.h"

namespace OpenApoc
{

// Detached preview. Only build() creates campaign facilities and their labs.
class StartingBaseLayout
{
  private:
	const GameState &state;
	const BaseLayout &layout;
	Base preview;
	std::map<UString, unsigned> remaining;
	bool valid = false;

	// Expand the remaining counts into the room order used by the search.
	std::vector<StateRef<FacilityType>> rooms() const;

  public:
	// Create an empty plan for the building's grid and the campaign's initial facilities.
	StartingBaseLayout(const GameState &state, const BaseLayout &layout);

	const Base &getPreview() const { return preview; }
	const std::map<UString, unsigned> &getRemaining() const { return remaining; }
	bool canPlace(StateRef<FacilityType> type, Vec2<int> pos) const;
	// Place a room from the starting allocation. Invalid moves leave the plan unchanged.
	bool place(StateRef<FacilityType> type, Vec2<int> pos);
	// Return the removed room type, or an empty reference for an empty tile or the lift.
	StateRef<FacilityType> remove(Vec2<int> pos);
	// Restore the starting allocation and keep the lift in place.
	void reset();
	bool complete() const;
	// Replace the current plan with a full fit found by a bounded search.
	bool autoPlace();
	// Try the normal random layout first and use the bounded search if it cannot find one.
	bool randomPlace(GameState &state);
	// Commit the rooms to a base that still has only its lift. Return false on mismatch.
	bool applyTo(GameState &state, Base &base) const;
	// Build the complete plan on its original site. Return null if the plan cannot be used.
	sp<Base> build(GameState &state, StateRef<Building> building) const;
};

} // namespace OpenApoc
