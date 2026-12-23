#pragma once

#include "game/state/gametime.h"
#include "library/strings.h"
#include "library/vec.h"
#include <vector>

namespace OpenApoc
{

class GameState;

class EventMessage
{
  public:
	static const Vec3<int> NO_LOCATION;

	// A log line holds at most this many characters (doc/city-messages-spec.md)
	static const size_t LINE_LENGTH = 55;

	GameTime time;
	UString text;
	Vec3<int> location;
	// The city the line was posted in, and a vehicle to centre on instead of the location
	UString city;
	UString vehicle;
	// Identifies the line while the game runs, for the ticker (not saved)
	uint64_t id = 0;

	EventMessage(GameTime time, UString text, Vec3<int> location);
	EventMessage(GameTime time, UString text);
	EventMessage() = default;

	// Splits a text into log lines the way the original does: after the last space that keeps
	// the line shorter than LINE_LENGTH
	static std::vector<UString> split(const UString &text);
};

}; // namespace OpenApoc
