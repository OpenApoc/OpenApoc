#include "framework/jukebox.h"
#include "dependencies/pugixml/src/pugixml.hpp"
#include "framework/configfile.h"
#include "framework/data.h"
#include "framework/framework.h"
#include "framework/logger.h"
#include "framework/sound.h"
#include "library/xorshift.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <mutex>

namespace OpenApoc
{
namespace
{

// The original's group numbers: a higher group cuts the playing track (doc/music-spec.md 1)
int groupOf(JukeBox::PlayList list)
{
	switch (list)
	{
		case JukeBox::PlayList::City:
			return 1;
		case JukeBox::PlayList::Tactical:
			return 2;
		case JukeBox::PlayList::Action:
			return 3;
		case JukeBox::PlayList::Alien:
			return 4;
		default:
			return 0;
	}
}

// A lower group waits until the playing track has streamed more than 50 buffers of 48 KB:
// about 28 seconds of 22050 Hz 16-bit stereo (doc/music-spec.md 1)
constexpr auto LOWER_GROUP_DELAY = std::chrono::seconds(28);

// Each pass of the original's main loop, at most 18.2 a second (the BIOS clock), moves the music's
// volume by 2000 x the group, of a full 32767, when it fades (doc/music-spec.md 1)
float fadeRate(JukeBox::PlayList group)
{
	return groupOf(group) * 2000.0f / 32767.0f * 1193182.0f / 65536.0f;
}

class JukeBoxImpl : public JukeBox
{
	Framework &fw;
	unsigned int position;
	std::vector<sp<MusicTrack>> trackList;
	PlayMode mode;
	PlayList list;
	Xorshift128Plus<uint64_t> rng;
	bool playlistsLoaded = false;

	std::map<PlayList, std::vector<UString>> playlists;

	// The group asked for, the original's track choice, when the playing track started and the
	// Action music option as last seen. The backend calls groupTrackEnded from its own thread,
	// holding its lock, so this lock is never held while calling the backend.
	std::recursive_mutex groupLock;
	PlayList wanted = PlayList::None;
	MusicPicker picker;
	std::chrono::steady_clock::time_point trackStarted;
	bool actionMusic = true;
	// A fade out before a change of group; a newer start or fade makes an older one's end void
	bool fadingOut = false;
	unsigned int fadeGeneration = 0;

	// Picks and loads the next track of a group; call with groupLock held
	sp<MusicTrack> nextGroupTrack(PlayList group)
	{
		auto &names = playlists[group];
		if (names.empty())
		{
			LogWarning("No tracks in music group {0}", groupOf(group));
			return nullptr;
		}
		auto index = picker.next(group, rng);
		if (index < 0 || index >= (int)names.size())
		{
			index = randBoundsExclusive(rng, 0, (int)names.size());
		}
		auto track = fw.data->loadMusic(names[index]);
		if (!track)
		{
			LogError("Failed to load music track \"{0}\"", names[index]);
		}
		trackStarted = std::chrono::steady_clock::now();
		return track;
	}

	// Cuts the playing track and fades in one of a group
	void startGroup(PlayList group)
	{
		sp<MusicTrack> track;
		{
			std::lock_guard<std::recursive_mutex> l(groupLock);
			this->list = group;
			this->wanted = group;
			this->fadingOut = false;
			this->fadeGeneration++;
			track = nextGroupTrack(group);
		}
		if (!track)
		{
			return;
		}
		this->fw.soundBackend->setTrack(track);
		this->fw.soundBackend->fadeMusicIn(fadeRate(group));
		this->fw.soundBackend->playMusic(groupTrackEnded, this);
	}

	// Fades the playing track out; then one of the group asked for by then fades in
	void fadeToGroup(PlayList group)
	{
		unsigned int generation;
		{
			std::lock_guard<std::recursive_mutex> l(groupLock);
			this->wanted = group;
			this->fadingOut = true;
			generation = ++this->fadeGeneration;
		}
		this->fw.soundBackend->fadeMusicOut(fadeRate(group),
		                                    [this, generation]() { fadedOut(generation); });
	}

	void fadedOut(unsigned int generation)
	{
		sp<MusicTrack> track;
		PlayList group;
		{
			std::lock_guard<std::recursive_mutex> l(groupLock);
			if (generation != this->fadeGeneration || !this->fadingOut ||
			    this->wanted == PlayList::None)
			{
				return;
			}
			this->fadingOut = false;
			group = this->wanted;
			this->list = group;
			track = nextGroupTrack(group);
		}
		if (track)
		{
			this->fw.soundBackend->setTrack(track);
			this->fw.soundBackend->fadeMusicIn(fadeRate(group));
		}
	}

	// At a track's end the next one comes from the group then asked for, and fades in
	static void groupTrackEnded(void *data)
	{
		JukeBoxImpl *jukebox = static_cast<JukeBoxImpl *>(data);
		sp<MusicTrack> track;
		PlayList group;
		{
			std::lock_guard<std::recursive_mutex> l(jukebox->groupLock);
			if (jukebox->wanted == PlayList::None)
			{
				return;
			}
			jukebox->fadingOut = false;
			jukebox->fadeGeneration++;
			group = jukebox->wanted;
			jukebox->list = group;
			track = jukebox->nextGroupTrack(group);
		}
		if (track)
		{
			jukebox->fw.soundBackend->setTrack(track);
			jukebox->fw.soundBackend->fadeMusicIn(fadeRate(group));
		}
	}

	PlayList withActionOption(PlayList group)
	{
		if (group == PlayList::Action && !config().getBool("Options.Misc.ActionMusic"))
		{
			return PlayList::Tactical;
		}
		return group;
	}

  public:
	JukeBoxImpl(Framework &fw) : fw(fw), position(0), mode(PlayMode::Shuffle), list(PlayList::None)
	{
		// Use the time to give a little initial randomness to the shuffle rng
		auto time_now = std::chrono::system_clock::now();
		uint64_t time_seconds =
		    std::chrono::duration_cast<std::chrono::seconds>(time_now.time_since_epoch()).count();
		rng.seed(time_seconds);
	}
	~JukeBoxImpl() override { this->stop(); }

	void shuffle() { std::shuffle(trackList.begin(), trackList.end(), rng); }

	void play(PlayList list, PlayMode mode) override
	{
		if (!playlistsLoaded)
		{
			LogWarning("JukeBox::play() called without any playlists loaded");
			return;
		}
		if (list == PlayList::None)
		{
			this->stop();
			return;
		}
		list = withActionOption(list);
		{
			std::lock_guard<std::recursive_mutex> l(groupLock);
			this->actionMusic = config().getBool("Options.Misc.ActionMusic");
			if (this->list == list)
			{
				this->wanted = list;
				return;
			}
		}
		startGroup(list);
	}

	void request(PlayList list) override
	{
		if (!playlistsLoaded || list == PlayList::None)
		{
			return;
		}
		auto option = config().getBool("Options.Misc.ActionMusic");
		list = withActionOption(list);
		bool cut;
		{
			std::lock_guard<std::recursive_mutex> l(groupLock);
			// Changing the option starts a new track at once, even during a fade
			bool optionChanged = option != this->actionMusic;
			this->actionMusic = option;
			this->wanted = list;
			if (!optionChanged && (this->fadingOut || this->list == list))
			{
				return;
			}
			if (!optionChanged && this->list != PlayList::None &&
			    groupOf(list) < groupOf(this->list) &&
			    std::chrono::steady_clock::now() - trackStarted <= LOWER_GROUP_DELAY)
			{
				return;
			}
			cut = optionChanged || this->list == PlayList::None;
		}
		if (cut)
		{
			startGroup(list);
		}
		else
		{
			fadeToGroup(list);
		}
	}

	void play(const std::vector<UString> &tracks, PlayMode mode) override
	{
		{
			std::lock_guard<std::recursive_mutex> l(groupLock);
			this->list = PlayList::None;
			this->wanted = PlayList::None;
			this->fadingOut = false;
			this->fadeGeneration++;
		}
		this->fw.soundBackend->fadeMusicIn(0.0f);
		this->trackList.clear();
		this->position = 0;
		this->mode = mode;
		for (auto &track : tracks)
		{
			auto musicTrack = fw.data->loadMusic(track);
			if (!musicTrack)
				LogError("Failed to load music track \"{0}\" - skipping", track);
			else
				this->trackList.push_back(musicTrack);
		}
		if (mode == PlayMode::Shuffle)
			shuffle();
		this->progressTrack(this);
		this->fw.soundBackend->playMusic(progressTrack, this);
	}

	static void progressTrack(void *data)
	{
		JukeBoxImpl *jukebox = static_cast<JukeBoxImpl *>(data);
		if (jukebox->trackList.empty())
		{
			LogWarning("Trying to play empty jukebox");
			return;
		}
		if (jukebox->position >= jukebox->trackList.size())
		{
			LogInfo("End of jukebox playlist");
			return;
		}
		LogInfo("Playing track {0} ({1})", jukebox->position,
		        jukebox->trackList[jukebox->position]->getName());
		jukebox->fw.soundBackend->setTrack(jukebox->trackList[jukebox->position]);

		jukebox->position++;
		if (jukebox->position >= jukebox->trackList.size())
		{
			if (jukebox->mode == PlayMode::Loop)
			{
				jukebox->position = 0;
			}
			else if (jukebox->mode == PlayMode::Shuffle)
			{
				jukebox->position = 0;
				jukebox->shuffle();
			}
		}
	}

	void stop() override
	{
		{
			std::lock_guard<std::recursive_mutex> l(groupLock);
			this->list = PlayList::None;
			this->wanted = PlayList::None;
			this->fadingOut = false;
			this->fadeGeneration++;
		}
		fw.soundBackend->stopMusic();
	}

	void loadPlaylists() override
	{
		const std::map<PlayList, UString> playlistPaths = {
		    {PlayList::City, "playlists/city.xml"},
		    {PlayList::Tactical, "playlists/tactical.xml"},
		    {PlayList::Action, "playlists/action.xml"},
		    {PlayList::Alien, "playlists/alien.xml"},

		};

		for (const auto &[playlist, path] : playlistPaths)
		{
			auto file = fw.data->fs.open(path);
			if (!file)
			{
				LogWarning("Failed to open playlist file \"{0}\"", path);
				continue;
			}
			auto data = file.readAll();
			if (!data)
			{
				LogWarning("Failed to read playlist file \"{0}\"", path);
				continue;
			}

			pugi::xml_document doc;
			auto result = doc.load_buffer(data.get(), file.size());
			if (!result)
			{
				LogWarning("Failed to parse playlist \"{0}\" - \"{1}\" at \"{2}\"", path,
				           result.description(), result.offset);
				continue;
			}
			auto node = doc.child("openapoc_playlist");
			if (!node)
			{
				LogWarning("No root \"openapoc_playlist\" element in playlist file \"{0}\"", path);
				continue;
			}

			for (auto child = node.first_child(); child; child = child.next_sibling())
			{
				UString nodename = child.name();
				if (nodename == "playlist_entry")
				{
					UString entry = child.text().as_string();
					this->playlists[playlist].push_back(entry);
				}
			}
		}
		this->playlistsLoaded = true;
	}
};

} // namespace

int MusicPicker::next(JukeBox::PlayList list, Xorshift128Plus<uint64_t> &rng)
{
	// Each group's tracks by the index rolled: the calm group plays AMBIENCE (0) or SILENCE (9),
	// the tense one never UNSETTLE (9) and EVILNEAR (1) twice as often (doc/music-spec.md 2)
	static const std::map<JukeBox::PlayList, std::vector<int>> rows = {
	    {JukeBox::PlayList::City, {0, 0, 0, 0, 0, 0, 9, 9, 9, 9}},
	    {JukeBox::PlayList::Tactical, {1, 4, 0, 3, 2, 1, 5, 6, 7, 8}},
	    {JukeBox::PlayList::Action, {0, 1, 2, 3, 4, 5, 6, 7}},
	    {JukeBox::PlayList::Alien, {0, 1, 2, 3, 4}}};
	// One calm pick in five after a normal one: BODYBAG, MOODY, CREEPY or DANGER
	static const std::vector<int> calmExtras = {2, 2, 2, 2, 2, 7, 7, 7, 7, 7, 3, 3, 3, 3, 3, 4, 4};

	auto row = rows.find(list);
	if (row == rows.end())
	{
		return -1;
	}
	if (list == JukeBox::PlayList::City && !lastWasExtra && randBoundsInclusive(rng, 0, 4) == 0)
	{
		lastWasExtra = true;
		lastList = JukeBox::PlayList::None;
		return calmExtras[randBoundsExclusive(rng, 0, (int)calmExtras.size())];
	}
	lastWasExtra = false;
	auto &tracks = row->second;
	int track = tracks[randBoundsExclusive(rng, 0, (int)tracks.size())];
	// The same group as last time rolls again, up to 100 times, to avoid the same track
	if (list == lastList)
	{
		for (int roll = 1; roll < 100 && track == lastTrack; roll++)
		{
			track = tracks[randBoundsExclusive(rng, 0, (int)tracks.size())];
		}
	}
	lastList = list;
	lastTrack = track;
	return track;
}

up<JukeBox> createJukebox(Framework &fw) { return mkup<JukeBoxImpl>(fw); }
} // namespace OpenApoc
