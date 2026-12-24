#pragma once

#include "library/sp.h"
#include "library/strings.h"
#include "library/xorshift.h"
#include <cstdint>
#include <vector>

namespace OpenApoc
{

class Framework;

class JukeBox
{
  public:
	enum class PlayMode
	{
		Once,
		Loop,
		Shuffle
	};
	enum class PlayList
	{
		None,
		City,
		Tactical,
		Action,
		Alien
	};
	virtual ~JukeBox() = default;
	// Starts a list at once. City, Tactical, Action and Alien are the original's music groups 1
	// to 4: their tracks are picked as the original picks them and fade in, and the mode does
	// not apply.
	virtual void play(PlayList list, PlayMode mode = PlayMode::Shuffle) = 0;
	// Asks for a group as the original's music service does, every frame (doc/music-spec.md 1):
	// for a higher group the playing track fades out at once, then a track of the group fades
	// in; a lower one waits until the track has played about 28 seconds, or ends. With the Action
	// music option off, Action plays as Tactical.
	virtual void request(PlayList list) = 0;
	virtual void play(const std::vector<UString> &tracks, PlayMode mode = PlayMode::Shuffle) = 0;
	virtual void stop() = 0;
	virtual void loadPlaylists() = 0;
};

// The original's choice of the next track of a group (doc/music-spec.md 2). Returns the index
// of the track in the group's playlist.
class MusicPicker
{
	JukeBox::PlayList lastList = JukeBox::PlayList::None;
	int lastTrack = -1;
	bool lastWasExtra = false;

  public:
	int next(JukeBox::PlayList list, Xorshift128Plus<uint64_t> &rng);
};

up<JukeBox> createJukebox(Framework &fw);

} // namespace OpenApoc
