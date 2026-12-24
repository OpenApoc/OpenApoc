# Music

How the original X-COM: Apocalypse chooses its music. Worked out from the patched GOG programs:
`UFO2P.EXE` (the city program) and `TACP.EXE` (the battle program); CD v1.0 behaves the same.
This describes behaviour only, in our own words. Addresses are those of the GOG programs.

## 1. Music groups

The `MUSIC` file holds 33 tracks in four groups, the original's `/MUSIC/GROUP_n/` names:

| Group | OpenApoc playlist | Tracks, in order |
|---|---|---|
| 1 calm | `city.xml` | AMBIENCE, BIGDARK, BODYBAG, CREEPY, DANGER, EERIE, HOLLOW, MOODY, SEWER, SILENCE |
| 2 tense | `tactical.xml` | DARKWIND, EVILNEAR, HUNTING, NOTALONE, SCARY, TROUBLE, HYPE_UP, ORGANIC, SLOWMO, UNSETTLE |
| 3 action | `action.xml` | ACTION, CHASE, DRAMA1, HORROR1, ACTION1, ACTION2, DRAMA2, HORROR2 |
| 4 alien | `alien.xml` | FEAR, LOWTONE, MINDMAZE, STRANGE, TEXTURE |

The city program's track length table (`0x193FA8` in the GOG file, 16 per group) gives the same
lengths, in the same order, as OpenApoc's playlist entries, so playlist index n is the original's
track n of the group.

**The group wanted**, asked for on every pass of each program's main loop:

- City: the alien group in the alien dimension. Otherwise, by the alien UFOs present in the human
  city (counted whether X-COM has seen them or not): none the calm group, 1 to 5 the tense group,
  6 or more the action group.
- Battle: the action group while the player's side sees a unit that is alive, conscious, not the
  player's, and hostile to the player or the player to it; otherwise the tense group. It is asked
  only while game time runs. The battle never asks for the calm or the alien group.
- Once the city has been in the alien dimension, a wanted calm group plays as the alien group
  until the city program restarts: after a battle, or a load.
- With the Action music option off, a wanted action group plays as the tense group. Changing the
  option starts a new track at once.

**Changing group** (`0xB5FD0` city, `0xAFDF0` battle):

- A higher group than the one playing starts a change at once.
- A lower group waits until the playing track has streamed more than 50 buffers of 48 KB, about
  28 seconds of 22050 Hz 16-bit stereo, or until it ends.
- A change fades the playing track out; then a track of the group wanted by then is picked and
  fades in. While the track fades out, no other change starts.
- When a track ends, or after the Action music option changes, the next track comes at once from
  the group then wanted, and fades in.

**Fades** (`0xB7190` starts one, `0xB7070` moves it on; the music service calls it once per pass):

- The music's volume runs from 0 to V = 32767 x music volume / 1000 x master volume / 1000 (the
  options screen's sliders).
- A fade moves the volume by 2000 x g each pass, g being the group the change is for: down to 0
  for a fade out, up from 0 to V for a fade in. So a fade at a lower volume is shorter.
- Both programs run their main loop at most once per tick of the BIOS clock (interrupt 1Ah, 18.2
  ticks a second): the city program waits for the next tick at the end of each pass (`0x10940`),
  the battle program likewise, except during the player's own turn in turn-based play (`0x11904`).
  At full volume and full speed a fade takes 17 passes for group 1 (0.93 s), 9 for group 2
  (0.49 s), 6 for group 3 (0.33 s) and 5 for group 4 (0.27 s).
- Before a battle the city program starts a fade out of 4000 a pass (`0xACD29`), runs the music
  service once and shows "Loading": the music in effect stops.

**OpenApoc with this change:** `JukeBox::request` follows these rules, with the 28 seconds measured
on the clock from the track's start; `GameState::getCityMusic` and `BattleView::update` choose the
group. The fades are kept in the sound backend (`SoundBackend::fadeMusicIn` and `fadeMusicOut`), at
the original's full-speed rate: 2000 x g / 32767 x 18.2 of full volume a second. The main menu and
each screen's start choose a group at once, and its track fades in. **OpenApoc before:** the city
always played group 1 (group 4 in the alien dimension), the battle always group 2, group 3 never
played, the Action music option was saved but never read, and there were no fades.

## 2. Track choice

Each group has a row of 10 entries at `0x131C0C`; a pick rolls an index from 0 to n inclusive
(n = 9, 9, 7, 4 for groups 1 to 4) and plays the row's track:

| Group | Row (track numbers) |
|---|---|
| 1 | 0 0 0 0 0 0 9 9 9 9 (AMBIENCE 6 in 10, SILENCE 4 in 10) |
| 2 | 1 4 0 3 2 1 5 6 7 8 (EVILNEAR twice as often, UNSETTLE never) |
| 3 | 0 1 2 3 4 5 6 7 |
| 4 | 0 1 2 3 4 |

- When the group is the same as the last pick's, it rolls again, up to 100 rolls in all, while the
  track is the last one.
- Group 1 only: after a normal pick, one pick in five (a roll of 0 from 0 to 4) comes instead from
  a list of 17 at `0x131CC0`: BODYBAG, MOODY and CREEPY five times each, DANGER twice. The next
  pick is then always a normal one, and does not roll again against the last.
- BIGDARK, EERIE, HOLLOW, SEWER and UNSETTLE are never played.

**OpenApoc with this change:** `MusicPicker` makes the same choice. **OpenApoc before:** each
playlist was shuffled.

Confidence: high for the tables, the group rules, the cut-or-wait rule and the fades. The fade
times assume the original at full speed: on a slow machine a pass takes longer than a BIOS tick.
