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

- A higher group than the one playing cuts the track at once (with a fade).
- A lower group waits until the playing track has streamed more than 50 buffers of 48 KB, about
  28 seconds of 22050 Hz 16-bit stereo, or until it ends.
- When a track ends, the next one comes from the group then wanted.

**OpenApoc with this change:** `JukeBox::request` follows these rules, with the 28 seconds measured
on the clock from the track's start; `GameState::getCityMusic` and `BattleView::update` choose the
group. The main menu and each screen's start still choose a group at once. Not done: the fades
(their length unit was not resolved). **OpenApoc before:** the city always played group 1 (group 4
in the alien dimension), the battle always group 2, group 3 never played and the Action music option
was saved but never read.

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

Confidence: high for the tables, the group rules and the cut-or-wait rule. Open: the fade length
unit.
