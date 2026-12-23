# Battle briefings

How the original X-COM: Apocalypse chooses and shows the briefing before a battle. Worked out from
the patched GOG programs (`UFO2P.EXE` for the choice, `TACP.EXE` for the screen and the texts); CD
v1.0 behaves the same and holds the same texts. This describes behaviour only: no original code.
Addresses are those of the GOG programs unless stated. Screen coordinates are on the 640x480
screen; rectangles are (x1,y1)-(x2,y2), inclusive.

## 1. Text drawing and string tables

Both programs use the same text routine (TACP `0x32BA0`, UFO2P `0x27020`): string, colour, x, y,
and a font selector pushed on the stack. Font 0 = `UFODATA/SMALFONT` (14-pixel lines), 1 =
`UFODATA/SMALLSET` (12-pixel lines, no colour), 2 = `UFODATA/BIGFONT` (28-pixel lines). The colour
picks a shade set for fonts 0 and 2. Four one-shot settings change the layout of the next call and
are then reset: wrap at an absolute x (TACP `0xE60A8`, UFO2P `0xD4D12`), centre each line on an x
(`0xE60AA` / `0xD4D14`), centre the block vertically on a y (`0xE60AC` / `0xD4D16`), and a line
limit (default 100). Words break at spaces and hyphens. Every screen title in both programs is
BIGFONT, colour 0xE6, centred on x = 320 at y = 6.

TACP string lookup `0x5B360(group, item)`: group pointer table at `0x292D18`, then skips `item`
NUL-terminated strings (the same scheme as UFO2P `0x63800`). Groups used below: 24 battle messages,
35 options/save texts, 36 tooltips, 39 briefing texts, 40 briefing titles, 50 ordinals, 51 weekdays,
26 month names.

## 2. Battle briefings

### Where the texts are

In TACP.EXE itself, not in a data file. Group 39 holds 23 texts (items 0-22), group 40 the 23
matching titles. Both are indexed by the same **briefing index**. TACP_GOG.EXE file offsets (VA =
offset - 0x2DE323 + 0x290A7F):

| Index | Kind | Text start (file offset), length | Title (group 40) | Picture (table `0xB2040`) |
|---|---|---|---|---|
| 0 | Investigate a building in the human city (alien extermination) | `0x2DE323`, 597 | MISSION BRIEFING | `TACDATA/BRIEF.PCX` |
| 1 | Raid on an organisation's building | `0x2DE579`, 439 | MISSION BRIEFING | `BRIEF2.PCX` |
| 2 | Alien attack on an X-COM base, more than one base left | `0x2DE731`, 328 | BASE ATTACK | `BRIEF4.PCX` |
| 3 | Alien attack on the last X-COM base | `0x2DE87A`, 354 | BASE ATTACK | `BRIEF4.PCX` |
| 4 | Placeholder "NOT USED! - you should not see this message" | `0x2DE9DD`, 43 | MISSION BRIEFING | `BRIEF5.PCX` |
| 5 | Incubator Chamber (function 0) | `0x2DEA09`, 251 | MISSION BRIEFING | `ALIENM6.PCX` |
| 6 | Spawning Chamber (1) | `0x2DEB05`, 490 | MISSION BRIEFING | `ALIENM10.PCX` |
| 7 | Food Chamber (2) | `0x2DECF0`, 481 | MISSION BRIEFING | `ALIENM4.PCX` |
| 8 | Megapod Chamber (3) | `0x2DEED2`, 444 | MISSION BRIEFING | `ALIENM1.PCX` |
| 9 | Sleeping Chamber (4) | `0x2DF08F`, 472 | MISSION BRIEFING | `ALIENM9.PCX` |
| 10 | Organic Factory (5) | `0x2DF268`, 399 | MISSION BRIEFING | `ALIENM8.PCX` |
| 11 | Alien Farm (6) | `0x2DF3F8`, 528 | MISSION BRIEFING | `ALIENM3.PCX` |
| 12 | Control Chamber (7) | `0x2DF609`, 262 | MISSION BRIEFING | `ALIENM2.PCX` |
| 13 | Maintenance Factory (8) | `0x2DF710`, 357 | MISSION BRIEFING | `ALIENM7.PCX` |
| 14 | Dimension Gate Generator (9) | `0x2DF876`, 546 | MISSION BRIEFING | `ALIENM5.PCX` |
| 15-18 | Placeholders "NOT USED! ..." (43 each, `0x2DFA99`, `0x2DFAC5`, `0x2DFAF1`, `0x2DFB1D`) | | MISSION BRIEFING | `ALIENM1`, `ALIENM5`, `ALIENM1`, `ALIENM5` |
| 19 | Battle not set up by the city campaign (raiders vs defenders) | `0x2DFB49`, 271 | TACTICAL SCENARIO | `BRIEF2.PCX` |
| 20 | Crashed UFO (both cities) | `0x2DFC59`, 362 | MISSION BRIEFING | `BRIEF3.PCX` |
| 21 | Organisation raid on an X-COM base, more than one base left | `0x2DFDC4`, 332 | BASE ATTACK | `BRIEF4.PCX` |
| 22 | Organisation raid on the last X-COM base | `0x2DFF11`, 323 | BASE ATTACK | `BRIEF4.PCX` |

Group 40 titles start at file `0x2E0056`. The texts contain the original's typos ("destruction of  the", "exit the as soon as possible",
"disable the  building", "forever.Victory", "die  than"), which a faithful copy keeps. The 2/3
and 21/22 pairs differ only in "The Aliens" vs "Hostile troops" (2/21: lose the base if you
retreat; 3/22: "the fate of humanity"; 22 also drops "by eliminating all invading forces").

### How the kind reaches the battle program

The city program chooses the index and writes it into `scenario/scenario.dat` at **+0xB4** (UFO2P
`0x2440A0`, the block at `0x243FEC`; TACP reads the file to `0x1ED294`, so `0x1ED348`). TACP does
nothing else with it. The chooser is UFO2P `0xB5110`, called from the scenario set-up `0xB0B90`
(called from the battle set-up `0xACDC0`, from `0xACB00`) with the attacking organisation as its
argument:

1. If the scenario flag (+0x34, `0x244020`) is not 1 -> 19. The campaign set-up always writes 1,
   so 19 only appears for battles whose `scenario.dat` was written by something other than the
   city campaign.
2. In the alien dimension: UFO battle -> 20; otherwise, if the building's research topic
   (88 + function, "complete" byte at `0xDE2B8 + 10*(88+f)`) is not complete -> 4, else 5 + function.
   (A building can only be raided once that topic is complete, so 4 should never show.)
3. In the human city: UFO battle (city kind 1) -> 20; base defence (city kind 5): count the active
   bases (16 slots at `0xD9443`, stride 0x2BE); attacker is the Aliens (organisation 1) -> 3 when
   only one base is left, else 2; any other attacker -> 22 / 21; raid on a building (city kind 3)
   -> 1; any other building battle (kinds 0, 2, 4: investigations, "Commence Investigation") -> 0.

City battle kinds at the callers of `0xACB00`: 5 with attacker 1 from a UFO attacking a base
(`0x3B1A8`, `0x3B39A`); 5 with the organisation from the raid queue (`0x9A449`); 1 for a UFO
(`0x3B575`); 2 from the "Commence Investigation" dialog (`0x60B6F`); 0 in the alien dimension and
3 in the city from the building order at `0x718DA`; `0x7157E` passes a computed kind.

The scenario block also carries what the screen prints: date and time (+0x3C year, +0x40 month,
+0x44 weekday, +0x48 day, +0x4C hour, +0x50 minute) and, for a building with a base, the base's
name at +0xC0 (UFO2P copies it from the base record, `0xD9430 + 0x2BE*base`).

### The screen (TACP `0xB2B20`)

- Background: the picture for the index (table `0xB2040`, 23 entries). Its own palette is loaded
  for the screen and the previous palette restored afterwards. (If an entry were empty it would
  use `tacdata/brief.pcx` at battle start or `tacdata/debrief.pcx` from Review briefing; all 23
  are filled.)
- Title: group 40 item = index; BIGFONT, colour 0xE6, centred on x = 320, y = 6 (clip 0..640 x 6..30).
- Then, clipped to x 341..630, y 30..470:
  - Date line at (341, 59), SMALFONT colour 1: weekday (group 51), ", ", ordinal day (group 50,
    "1st".."31st"), month (group 26, " March, " with its spaces), year: e.g.
    "Tuesday, 7th March, 2084". Then 16 pixels further right on the same line the time "HH:MM",
    both with a leading zero below 10.
  - Base attacks (2, 3, 21, 22): the base name at (341, 83), wrapped at x = 591, then the text at
    (341, 115). All other kinds: the text at (341, 83).
  - Text: SMALFONT colour 1, wrapped at x = 591 (lines at most 250 pixels), 14-pixel lines.
- Status lines while the battle loads ("Loading", "Initializing", "Deploying Units"; group 35
  items 13-16): `0x39C40`, SMALFONT centred on x = 320 and on y = 461 (area y 440..482).

### When it is shown and the buttons

- Battle start (`0x102A0`, call at `0x105D8`): after the scenario files are read, unless the
  program runs in DEMO mode (`0x27A805`), the flag `0x27F69D` is set (meaning not traced), or is
  loading a saved battle (`0x27F69F` != -1; that path goes straight to `ENTTACT.PCX`). The
  briefing is drawn, the "Loading"/"Initializing" lines appear on it, then `0x10AF0` adds the
  buttons and waits:
  - Start real time game: (473,432)-(522,481), tooltip 36/62.
  - Start turn-based game: (561,432)-(610,481), tooltip 36/63.
  - Multiplayer game: (542,438)-(573,469), tooltip 36/64, only when `0x27F69E` is set.
  - Button pictures come from the battle icon set (`0xE6138` slots +0xA8/+0xB4 and +0xAC/+0xB8,
    normal/pressed). No hotkeys. If `0xE6D66` is set the choice is made at once (real time).
  Then fade out, `UFODATA/ENTTACT.PCX` with "Loading" and "Deploying Units", deployment, and the
  battle view.
- Review briefing (tooltip 36/85, handler `0xA7000`, from the battle screen): the same screen
  (index from the scenario), one OK button at (561,432)-(610,481) bound to ENTER; ESCAPE also closes.

**OpenApoc with this change:** the extractor reads both groups from `TACP.EXE` (v1.0 offsets
0x2E0523 and 0x2E2256, identical to GOG's), `BattleBriefing` chooses the index as above and lays the
screen out as above. Battles not set up by the campaign (19) do not occur in OpenApoc: skirmishes
use the campaign's choice. Saves made before this change have no texts. **OpenApoc before**
(`battlebriefing.cpp`): same pictures for each kind (its ALIENMn mapping matches the table above),
placeholder texts, no base name, no "BASE ATTACK"/"TACTICAL SCENARIO" titles, no last-base variants
for organisation raids; its form puts the date at (343,61) and the text at (343,85) with width 280
(the original wraps at 591, i.e. 250 wide).

Side finding: in the alien dimension the scenario set-up also fills +0xB0 (`0xB50A0`,
reinforcement timer, `0x24409C`) = 36 x {f0: 20, f1: 18, f2: 35, f3: 10, f4: 40, f5: 20, f6: 12,
f7: 10, f8: 30, f9: 5}.

**Confidence/open:** high for the texts, the table and the chooser (read from code at both ends).
Open: what city kind `0x7157E` passes; the exact colours of shade sets 1 and 0xE6; v1.0 not
compared.
