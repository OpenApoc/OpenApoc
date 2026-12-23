# Front-end and battle screen art

Which pictures the original X-COM: Apocalypse uses for its main and difficulty menus, while a
saved game loads, and for the battle's own option, message, save and message pause screens; and
why the per-map battle palettes are not used. Worked out from the patched GOG programs
(`UFO2P.EXE`, the city program, and `TACP.EXE`, the battle program); CD v1.0 behaves the same.
This describes behaviour only: no original code. Addresses are those of the GOG programs. Screen
coordinates are on the 640x480 screen; rectangles are (x1,y1)-(x2,y2), inclusive. Text routine:
SMALFONT is OpenApoc's `smalfont`, BIGFONT its `bigfont`.

## 1. Loading picture CAR.PCX (UFO2P `0x12A90`)

`0x12A90` is the video/memory start-up step of the city program (called once from `0x10010`).
At its end it sets the whole palette to black, loads a 640x480 picture into the back buffer,
copies it to the screen and fades in (`0x88150`: ten steps 0, 10, .. 90 % with a 12 ms delay
each, then the full palette):

- `UFODATA/CAR.PCX` when the program was started to come back from a battle (launcher argument
  `TACTICAL`, `0xD4CBC` = 2) or to load a save (launcher codes 20-29, argument `SAVEGAME n`,
  flag `0xD4C81`, cleared here).
- `UFODATA/TITLES.PCX` on a plain start (before the main menu).

Nothing is drawn on it. There is no timed wait: the picture simply stays on screen while the rest
of the start-up runs (fonts, tables, then reading the city save and the battle results in
`0xB2A90`, or loading the save in `0xA49D0`) until the first city screen is drawn. If the
returning battle's scenario flag is 2 (not a campaign battle) the program goes to the main menu
instead of the after-battle step.

**OpenApoc with this change:** loading a saved game shows CAR.PCX. OpenApoc does not show it on the
way back from a battle, where it loads nothing. **OpenApoc before:** used its own loading screen;
never showed CAR.PCX. It did show TITLES.PCX behind its main menu.

**Confidence/open:** high. Open: whether after-battle message boxes appear over CAR.PCX before
the city view (not followed into `0xB3FA0`).

## 2. Main menu and difficulty menu

### Main menu (UFO2P `0xBA010`)

- Background `UFODATA/B-SETUP.PCX` (three empty grey bars are part of the picture), fade in.
- Labels, SMALFONT, colour 1, centred on x = 320: "Start Campaign Game" (41/1) at y = 178,
  "Load Saved Game" (41/2) at y = 216, "Quit" (41/4) at y = 254. Items 41/0 "X-COM III Setup
  screen" and 41/3 "Scenario Generator" are never drawn.
- Buttons (invisible hit areas over the bars):

| Rectangle | Hotkey | Action |
|---|---|---|
| (188,173)-(447,200) | ENTER | Start Campaign Game: difficulty screen, new game (`0xBA360`), "Welcome to X-COM Apocalypse" (24/25) in the message log, fade, centre on the first base (`0x61F50`) |
| (188,211)-(447,238) | L | Load Saved Game: load dialog `0xA31E0(1)`; loaded -> into the game; cancelled -> menu redrawn. **Only created when at least one `savegame/savegame.0n` or `savegame/tactgame.0n` exists** (`0xA3980`) |
| (188,249)-(447,276) | ESCAPE | Quit: exit code 0, back to DOS |

- Low disk space: once per run, before the first input, if free space is below 0x1E07800 bytes
  (31,488,000), a dialog: title "Warning" (41/5), text 41/6, buttons "CONTINUE" (41/7) and "QUIT"
  (41/8). CONTINUE redraws the menu; QUIT leaves the game.
- The v1.0 build (`0xB9178`) has the same three entries.

### Difficulty menu (UFO2P `0x62520`)

- Background `UFODATA/DIFFIC.PCX` (same art with five bars). The title 44/27 "SELECT DIFFICULTY"
  is not drawn.
- Labels SMALFONT, colour 0, centred on x = 320: Novice (44/28) y = 178, Easy (44/29) y = 216,
  Medium (44/30) y = 254, Hard (44/31) y = 292, Superhuman (44/32) y = 330.
- Buttons x 188..447, no hotkeys: (188,173)-(447,200) Novice, (188,211)-(447,238) Easy,
  (188,249)-(447,276) Medium, (188,287)-(447,314) Hard, (188,325)-(447,352) Superhuman. Each
  sets the difficulty (`0xE0C9C`) to 0..4; the screen ends on the first button press (there is
  no cancel button). Fade out, then the new game.

**OpenApoc with this change:** both menus use the original's pictures, bar positions, labels and the
main menu's Enter and L keys. OpenApoc's credits button sits below the bars, and the Campaign
Options button below the difficulty bars; the Load entry is always there. **OpenApoc before:** drew
both menus on TITLES.PCX with its own buttons.

**Confidence/open:** high (read from code and checked against the pictures; overlay renders were
made in the scratchpad, not kept). Open: the RGB of SMALFONT shade sets 0 and 1.

## 3. Battle screens (TACP)

- `TACDATA/MENUOPT.PCX`: the battle **Options** screen (`0xAE470`; called from `0xAE0A8` and
  three places in `0xAEE40`..`0xAEF14` after sub-screens). Title 35/55 "OPTIONS". Left column of
  buttons x 18..277: Save Game (35/83) (18,48)-(277,75), Load Game (35/84) (18,76)-(277,103),
  Delete Old Saved Game (35/85) (18,112)-(277,139), Abandon and Restart Game (35/79)
  (18,167)-(277,194), Quit X-COM Apocalypse (35/86) (18,195)-(277,222); labels SMALFONT colour 1
  centred on x = 147 and on y = 61, 89, 125, 180, 208. Right column centred on x = 435: Message
  Toggles (35/64), then check boxes drawn by `0x393E0` for Auto-scroll (35/58), Tool tips
  (35/101), Auto-execute remaining orders (35/102) and further labels, as on the city's options
  screen. Not traced further.
- `TACDATA/MESSAGET.PCX`: the battle **Message history** screen (`0x35C40`; from the battle
  screen `0xA7440` and `0xBA320`). Title 36/31 upper-cased ("MESSAGE HISTORY"), BIGFONT colour
  0xE6. List area (26,72)-(541,447). Buttons: OK (602,443)-(640,480) key ENTER (also ESCAPE),
  scroll up (555,58)-(577,82) key UP, scroll down (555,441)-(577,463) key DOWN. Its redraw path
  asks for title 37/380, which does not exist in TACP's tables (an empty string; harmless leftover).
- `TACDATA/SAVEGAME.PCX`: the battle **save / load / delete** screen (`0x77CD0`, called by the
  three screens at `0x77CB0`, `0x77E07`, `0x78362`, `0x78478`). Title by mode `0x293024`: 0
  "SAVE GAME" (35/94), 1 "LOAD GAME" (35/95), 2 "DELETE OLD SAVED GAME" (35/96).
- `TACDATA/TACBORD4.DAT` (640x128 raw, 0x14000 bytes) is **not a real-time pause border**: it is
  the **message pause panel** (`0x37780`, from `0x375F3`). When a battle message whose toggle is
  set (per-type flags at `0x27EFE4`) fires in real time, outside multiplayer, the lower 128 rows of
  the screen (y 352..479) are replaced by TACBORD4, the message is drawn SMALFONT colour 0 centred
  on x = 320 and on y = 378 (wrap at x = 480), and "Always pause to display this message?" (24/32)
  at (137,437). Palette entries 252-255 are set from the table at `0x284D24` while it is up. The
  game waits for the player; afterwards the normal border comes back: `TACBORD2.DAT` if
  `0xE4D54` is set, `TACBORD3.DAT` if a unit is selected (`0xE9E40` != -1), else `TACBORD.DAT`.
- `UFODATA/ENTTACT.PCX` is the TACP loading picture after the briefing (and when a saved battle is
  loaded), with the "Loading"/"Deploying Units" status lines.

**OpenApoc with this change:** in battle, OpenApoc's options, message history and save screens show
the three TACDATA pictures, and its pause notification uses TACBORD4 with the text positions above
(its buttons and check box keep OpenApoc's positions, which match the picture). Not done: the
"Loading"/"Deploying Units" lines on ENTTACT.PCX.

**Confidence/open:** high for which screen uses which file and the titles; medium for the
options screen's right column (not traced line by line). Open: the button pictures and check-box
positions on the options and save screens; what `0xE4D54` means (probably the turn-based border
set).

## 4. Per-map battle palettes

- **TACP does not load `MAPS/xx/MAPUNITS/PALETTE.PAL` during play.** Its only reference to
  `mapunits/palette.pal` (`0xE01A0`) is in `0x11F40`, a developer routine with no callers that
  draws a map's tile sets on screen and writes them out as PCX screenshots (`0x310F0`) using that
  palette. The battle runs on `TACDATA/TACTICAL.PAL` (loaded in `0x14030`).
- The city program copies the map's `MAPUNITS` files (`*.DAT`, `*.PCK`, `*.TAB` and
  `PALETTE.PAL`) for the battle (`0xB23F0`, called from `0xB0F70`), so the file travels with the
  map but is not used.
- The files: 8-bit RGB (TACTICAL.PAL is 6-bit). In 47 of the 48 maps they equal TACTICAL.PAL
  except index 0 and 240-244. Index 0 is a per-map background colour
  (mostly (100,120,150) in the city, (63,138,96) in alien buildings, blue or green in UFOs);
  240-244 are saturated marker colours (typically green, blue, black, light grey, grey).
  `35TUBES` holds a different, all-green palette. These look like map editor colours. In
  TACTICAL.PAL, 0 is black and 240-244 are dark greys (20,21,21)..(4,4,4).
- Palette animation in battle: no code writes indices 240-244. Index 251 is cycled by `0x10E50`
  through 12 steps (6-bit RGB table at `0x27F6A4`: (0,30,40), (0,35,35), (0,40,30), (0,45,35),
  (0,50,30), (0,55,25), (0,50,30), (0,45,35), (0,40,30), (0,35,35), (0,30,40), (0,25,45)), one
  step per pass of the battle main loop (`0x10F40`, also `0xB9BA6`). Entries 252-255 are set by
  the message panel (section 3).

**OpenApoc:** one battle palette, as the original. Index 251 (OpenApoc's "lift colour") pulses in
16 steps back and forth from (0,95,159) to (0,255,127); the original steps through the 12 colours
above once per main loop pass, which has no fixed rate. Left as it is.

**Confidence/open:** high that play never loads the per-map palette (single reference, in a
routine nothing calls). Open: what is drawn in colour 251 (the pulsing green-cyan).
