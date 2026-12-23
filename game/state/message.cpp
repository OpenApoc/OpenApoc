#include "game/state/message.h"
#include "battle/battle.h"
#include "game/state/gamestate.h"

namespace OpenApoc
{

const Vec3<int> EventMessage::NO_LOCATION = {-1, -1, -1};

EventMessage::EventMessage(GameTime time, UString text, Vec3<int> location)
    : time(time), text(text), location(location)
{
}

EventMessage::EventMessage(GameTime time, UString text) : EventMessage(time, text, NO_LOCATION) {}

std::vector<UString> EventMessage::split(const UString &text)
{
	std::vector<UString> lines;
	UString rest = text;
	while (rest.length() > LINE_LENGTH)
	{
		size_t cut = 0;
		for (size_t i = 0; i + 1 < LINE_LENGTH; i++)
		{
			if (rest[i] == ' ')
			{
				cut = i + 1;
			}
		}
		if (cut == 0)
		{
			cut = LINE_LENGTH;
		}
		lines.push_back(rest.substr(0, cut));
		rest = rest.substr(cut);
	}
	lines.push_back(rest);
	return lines;
}

}; // namespace OpenApoc
