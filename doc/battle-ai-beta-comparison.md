# Battle AI: the beta build compared with the release

Reverse-engineered behaviour notes, written from analysis of the original executables. They contain
no original code, decompiler output or disassembly; the raw analysis artifacts stay in the private
reverse-engineering workspace and must not be copied into OpenApoc.

Status: second pass, 2026-12-03. Every function of the battle AI was paired between the beta and
the release and diffed; the differences below were read by hand. The second pass read the
teleporter rules (AI and game), the pause after an order and the command handler. What was not
settled is listed under "Open questions".

## Why

Players say the AI "was nerfed or removed in part by release" and that beta aliens moved in
groups, swarmed and spammed grenades (UFOpaedia, page "Learning AI", user comments quoting the
beta; the page "Game versions and builds (Apocalypse)" describes the beta builds). The
[battle AI spec](battle-ai-spec.md) describes the release AI, so a beta build tells us what was
changed in the last weeks before release.

## Builds

| Build | `TACP.EXE` (battle) | `UFO2P.EXE` (city) |
|---|---|---|
| Beta, "Second Beta" (exe dated 12 June 1997, UFO2P 16 June) | SHA-1 `05cc388a273cd73aa521dd05988a743c7dfb81de`, 3 087 839 bytes | SHA-1 `735a3ad8b638907632603ed173f167467755dedc`, 1 721 515 bytes |
| CD v1.0 (19 June 1997) | `af32ccc371c153c514fb8e3cc80e765de380aef9` | `6be861d611548f5a00b0b3bc49a82ed29d25fd4a` |
| GOG = CD v1.0 `TACP4.EXE` / `UFO2P4.EXE` | `48ef00969d8880a0a152de1b652853fa7ac27393` | `e7488bf3de2efeaa3c1c72d3763eeeb35f727c56` |

- The beta came as a third-party DOSBox repack ("XCom Apocalypse BETA - FilmBoy84 Version"). Its
  game folder `XCOMA/` holds the beta programs and data; its `cd.iso` is an ordinary v1.0 CD (the
  same `TACP.EXE`/`UFO2P.EXE` as ours), so it is not the beta's own disc.
- The UFOpaedia identifies the Second Beta by its program date, 12/06/1997, which matches.
- Much of the beta's data differs from v1.0: art (alien sprites, briefing screens, equipment
  pictures), city maps, and some files exist in only one build. Its `TACDATA` has no factory AI
  files (`BRAIN0.DAT`, `EXPER0.DAT`, `WEAPEXP0.DAT`); its `BRAIN.DAT`, `EXPERIEN.DAT` (9972
  experiences) and `WEAPEXP.DAT` are dated January 2018, so they are the repacker's learned state,
  not the beta's factory files.
- The beta's battle program is laid out differently: code about 35 KB smaller, data object at
  0xD0000 instead of 0xE0000. Battle unit array at `0xF9DCC` (v1.0 `0x109ED0`); most data globals
  are v1.0 address - 0x10104.

## How it was compared

The beta has its own data layout (data object at another address), so functions cannot be paired
by the data addresses they use. They were paired by their instructions with data addresses
normalised away (functions identical apart from addresses first, then by similarity in between,
keeping link order); a beta to v1.0 data-address map was derived from the paired instructions, and
each pair was diffed with the beta's addresses translated. The same translation applied to the
decompiled routines let the two builds be compared side by side.

1597 v1.0 functions, 1548 beta functions, 1507 paired. In the AI range (v1.0 `0x89000`..`0xA3000`)
92 of 133 functions are identical apart from addresses. The rest were read by hand.

## Summary

**The learning AI was not removed or weakened between the beta and the release.** The model, the
scoring of a situation, the experience log, the grading, the rebuild at battle end, the squad
layer's actions and its 80/20 choice, the replace ratios, the give-up check, the enemy memory,
enemy groups, the danger map, the routes and the intercept simulation are the same in both builds
(identical functions, or the same logic with a different encoding). The beta also rebuilds its
model at battle end under the same conditions.

What changed is around that core. Most of it narrows when the AI acts or adds safety checks:

1. **The AI files are per campaign only in the release.** The beta's city program never
   mentions `BRAIN`, `EXPERIEN` or `WEAPEXP`: a new game does not reset the AI from factory copies,
   and saves do not store or restore it. In the beta the AI keeps learning across every campaign
   and every reload, so a save loaded after a lost battle still has what that battle taught it.
2. **Psionics in turn-based play.** The beta runs the psionic layer on every AI tick, turn-based
   turns included. The release only calls it when the game-speed factor is non-zero, that is in
   real time. So beta aliens with psionics attack in turn-based mode; release aliens do not
   start psionic attacks there.
3. **Teleporters.** Likewise, the AI's teleporter use runs every tick in the beta and only in
   real time in the release. The rule for teleporting changed too, for the player as well as the
   AI. In the beta a jump uses charge equal to its distance in tiles, so a teleporter can make
   several short jumps. In the release it needs a full charge and empties it. The release AI
   also restricts which units may jump (see the table below).
4. **Alien Dimension battles.** The release gives battles in alien-owned buildings a short squad
   stage list: actions 1..7 and 11, with no withdraw to safety (8) and no intercept (9, 10).
   The beta always runs all eleven actions. Both builds skip the give-up check in those battles.
   So in the release the aliens at home never retreat or set up interceptions; in the beta they
   do.
5. **Target and safety checks.** The release adds checks the beta lacks. Brainsuckers, poppers
   and hyperworms pick only living targets, and brainsuckers only conscious, eligible ones.
   "Move into range" picks the nearest enemy actually in line of sight. Mind-controlled units are
   resolved to the organisation that controls them. Idle units turn towards a noise they hear.
   Projectile origins are remembered as noise.

6. **A longer pause after each order.** A move or attack order given to a unit in contact with
   the enemy starts a per-unit countdown (+0x28A). Until it runs out the unit does not turn on
   its own towards an attacker. The release makes it 20 ticks longer (40 for units with +0x2A8
   set) than the beta's (behaviour + 1) x 40.

None of this changes the squad structure. Squad formation (lone units join the nearest squad of
fewer than 6, `0x9D938`), the enemy groups and the danger map are identical code in both builds.
The group moves are the same apart from the pause above. The claim that release
aliens act alone while beta aliens move in groups does not come from the AI routines compared
here. It may come from the learned state: the beta keeps learning across games, and the
repacker's `BRAIN.DAT` was trained over many battles, while a release campaign starts from the
factory model. It may also come from the scenario data, or from outside the AI routines (open
question 1).

## Differences in detail

Addresses: v1.0 first, then beta; the GOG twin of a v1.0 address is in the
[battle AI spec](battle-ai-spec.md) "Addresses" table.

| Where | Release (v1.0, GOG) | Beta |
|---|---|---|
| City program, new game, save, load (UFO2P) | Copies the factory files to `BRAIN.DAT`, `EXPERIEN.DAT`, `WEAPEXP.DAT` at new game; each save stores them and each load restores them (spec section 1) | No reference to any of these files: the working files in `TACDATA` simply persist |
| Battle main tick, AI block (`0x11620` / `0x11620`) | Squad, unit and item layers every AI tick; psionic layer (`0x9341C`) only when the speed factor `0xE6C24` is non-zero (real time) | Squad, unit, item and psionic layers every AI tick (`0x8E64C` called unconditionally) |
| Battle main tick, extra block | (none) | In real time, when global `0xD6C64` (v1.0 address `0xE6D68`) is set and the battle clock's units digit is 9 (once every 10 time units), calls three routines (`0x75970`, `0x75408`, `0xA3190`). Not analysed (open question 2) |
| Unit layer (`0x8FD58` / `0x8B1C0`): teleporter routine (`0x94E38` / `0x9007C`) | Called only in real time | Called every tick |
| Teleporter routine: who may jump | A unit under individual control, or one whose squad order (+0x41C) is none of actions 1..7 (gate `0x95284` lists 1..7 and "no order") | Every unit except a squad member whose squad order is action 1 (explore) |
| Teleporter routine: charge | Only when the teleporter is fully charged (its charge equals the item type's maximum) | When the charge, less 64 for a unit not under individual control, is at least the distance from the unit to its destination (+0x214..+0x218) in tiles |
| Teleporter routine: where to | The destination, or else the first free tile of 20 around it | Same: the destination, then 8 directions 2 and 3 tiles out, then 4 directions 4 tiles out; one unit jumps per tick, the next pass starts after it |
| Distance in tiles (beta `0x1E8D4`) | | Larger of the horizontal distance (2 x longer axis + shorter, in half tiles) and twice the vertical one, plus half the smaller, halved |
| Player's teleport order (`0xABB00` / `0xA58B0`) | Allowed only with a full teleporter | Allowed when the charge is at least the distance in tiles |
| Teleporting (`0xABC5C` / `0xA5A20`, command 0x17) | Sets the charge to 0 | Takes the distance in tiles off the charge |
| Unit layer, candidate filter | A separate check (`0x90920`): no actions 0x65..0x67, 0x6A, 0x6B, 0x6E, 0x6F for a unit whose +0x100 is 0; no 0x65, 0x6A, 0x6B without the item use flag (+0x2B8); no fire mode actions 0x6C, 0x6D unless `0x61C5C` allows them; no 0x6E when no target block is known or both candidates are 0x1A; civilians (organisation 27) only 0x6F; unit kind 11 never 0x6E. With a value of 0, action 0x70 and civilians' actions are taken at once | Inline: 0x6A..0x6D need the item use flag, 0x6E and 0x6F need +0x100 non-zero, civilians only 0x6F; only action 0x70 is taken at once with a value of 0 |
| Unit layer, fire mode action 0x6D | Mode 0 is left as is | Mode 0 is written explicitly |
| Travel time for a unit order (`0x920C0` / `0x8D244`) | Unchanged formula | Takes the unit's individual control flag (+0x46C) as an extra argument; the routine differs a lot (not analysed) |
| Pause after an order, +0x28A: set by individual control (`0x92AC0` / `0x8DD08`), the three group moves (`0xA41B0`, `0xA372C`, `0xA3BEC` / `0x9E69C`, `0x9DC58`, `0x9E0FC`) and the command handler (`0x3D9E4`: commands 1 move, 2 attack a unit, 5 move by waypoints and 9), each time only when the unit is in contact (`0x6A488`: it sees a live enemy or has a target or threat) | (behaviour +0x222 + 1) x 40 + 20, plus another 20 when +0x2A8 is set | (behaviour + 1) x 40. The group moves differ from the release only in this |
| Squad layer (`0x95490` / `0x906BC`) | Two stage lists: actions 1..11 then the final stage; in battles with scenario +0x38 = 1 and +0x60 = 1, actions 1..7, 11, final | One stage list, actions 1..11 then final, in every battle. Otherwise identical |
| Squad give-up check (`0x9BF90` / `0x97504`) | | Identical. Both skip it in the short-list battles |
| After a give-up (`0x9C37C` / `0x97084`): send the squad to its centre | First issues command 0x29 with up to 6 squad members who pass a route check (`0x9C868`), then tries two candidate targets (`0x9E460`, route check `0x9C65C`); members under individual control get command 0x1B (value 0); the move (command 1) carries all three coordinates of the centre | No command 0x29, one candidate target, no command 0x1B; the centre routine (`0x99348`) returns two values and the move's third coordinate is always 0. Whether that sends squads on upper floors to level 0 or is a different coordinate form was not checked |
| Brainsucker / popper / hyperworm routine (`0x90A18` / `0x8BE08`) | Targets must be alive (health > 0); a brainsucker's target must also be conscious and pass `0x6CDC0`; a hyperworm skips targets with +0x2BD set. Sets the order deadline from the travel time (`0x92708`, `0x920C0`, `0x92090`) and the unit's action state +0x2BC | No alive or conscious check: a brainsucker can go for a stunned or dead unit. Deadline without the travel-time step |
| Move into range (`0x91200` / `0x8C4F4`) | First finds the nearest unit of the target's side that is alive and visible (eye height = height x 4/5 + position, `0x691AC`), then searches positions; tiles of kinds 8 and 9 are skipped | No visibility search; no tile kind check |
| Noise memory: shot and movement (`0xA0518`, `0xA07E8` / `0x9B1C4`, `0x9B3C4`) | Listeners of unit kind 8 are excluded; an idle listener of the player's or a controlled side, not under individual control and standing at its order target, turns towards the noise (`0x691AC`, `0x4F440`) | No exclusion, no turning; the remembered weapon slot is filled only when the noise is from the expected weapon |
| Noise memory: projectile origin (`0xA0AA4`) | Exists | Missing: the beta does not record where a projectile came from |
| Item layer (`0x8A524` / `0x85D70`) and helpers | Mind control resolved: for an item carried by a mind-controlled unit, the controlling unit and organisation are looked up in the psionic link table `0x1CA968` (kind 6 links, `0x8A364`, `0x8A3E4`; kind 5 links, `0x8A43C`); more alive/conscious checks; uses unit +0x2BC and the global `0x292F44` | Value formulas the same (every constant of the value maths appears the same number of times); none of the link look-ups |
| Battle end (`0xB3B28` / `0xACE08`) | First ends every psionic link (`0x8951C` walks `0x1CA968`: a kind 6 link's unit gets stun = health + 1, i.e. is knocked out, then each link is closed by `0x8933C`) | Links are not ended there |
| Battle end, model rebuild | Same condition in both: not `DEMO` (`0x27A805`), not multiplayer (`0x1B7BAC`), and new graded experiences were appended this battle (`0x27985C`) | Same |

Routines that differ only slightly and were not read further: `0x97558` (adds a test for squad
order 99), `0x97A0C`, `0x93EDC`, `0x94C24`, `0x8933C`, `0x89788`, `0x89B8C`, `0x8E694`,
`0x8F338`, `0x8F9E0` (act on and use the chosen item, resume the previous move; their constants
show added alive and action-state checks), `0x9B058` and `0x9BB5C` (execute actions 9/10 and 11).
The intercept simulation (`0x9F2B0` / `0x9A19C`) uses the same constants and differs only in
encoding.

## What this means for OpenApoc

The beta confirms which parts are the stable core; those are exactly what OpenApoc implements.
OpenApoc follows the release (the spec) except for these points, where it follows the beta.
That is closer to the game as designed: the manual tells players they can exchange their AI
files to meet different behaviour, which only works when the files persist.

1. **AI files persist.** What the AI learns (experiences, weapon tables) is kept in the battle
   AI directory (option `Game.BattleAI.Directory`, default `./battleai`), as `experiences.txt` and
   `weapons.txt`. It is not stored in saved games, and neither a new game nor a load resets it.
   The files are read when a battle starts and written when it ends. With no files, the factory
   `EXPER0.DAT` and `BRAIN0.DAT` are used. Copying the two files gives another player's AI.
2. **Psionics** run in turn-based play too (on the side's own turn).
3. **Teleporters:** the AI uses them every tick in both modes, with the beta's rules (who may
   jump, the 64 reserve, landing tiles). A jump uses charge by distance for everyone, the player
   included.
4. **Alien Dimension:** OpenApoc always used the full stage list (the beta's). It now also skips
   the give-up check in alien-owned buildings, as both builds do.
5. **Pause after an order:** the beta's (behaviour + 1) x 40 ticks, during which a unit does not
   turn on its own (OpenApoc's default unit AI turning to an attacker or to an enemy it cannot fire
   at). It is started by the AI's move and attack orders. OpenApoc had no pause, so AI units
   reacted at once.

The release's target and safety checks (difference 5) stay: brainsuckers ignore dead and
unconscious targets.

Player reports that the beta AI was harder fit differences 1 to 3: an AI that never forgets
between games, plus psionics and teleporting in turn-based play.

## Related findings (release build)

Settled while comparing, and copied into the [battle AI spec](battle-ai-spec.md):

- `0x27A805` is the `DEMO` command-line switch of the battle program (switch strings `NET`, `WIN`,
  `NOENEMY`, `SOUND`, `GRAB`, `CONNECT`, `DEMO`, `TRAIN` at GOG `0xE00C4`..). The model is not
  rebuilt in demo mode.
- `0x27985C` is set only when graded experiences were written to `EXPERIEN.DAT` (`0x9F680`, GOG)
  or the trim kept a full file (`0x9F700`). No graded experience in a battle means no rebuild.
- Nothing in the rebuild condition looks for a CD. The UFOpaedia says the learning AI works only
  with a physical UK CD and "not in DOSBox". That is not supported by the battle program.
- The short stage list's battles: scenario +0x38 is the battle kind the city program writes
  (`0xB0B90`, GOG UFO2P: 1 = a building, 2 and 4 other kinds, 3 the kind with no building) and
  +0x60 is the building's owner organisation (building +0xC8). Both 1 means a building owned by
  the Aliens (organisation 1).
- After a give-up, the squad is sent back to its centre by `0x9A890` (GOG; v1.0 `0x9C37C`), with
  cautious settings. The spec had this routine only as a candidate for the second squad number.
  Units' +0x412 is written only by `0x966E0` and `0x96748` (v1.0).
- The GOG programs are byte-identical to the `TACP4.EXE` and `UFO2P4.EXE` that the v1.0 CD
  already carries next to `TACP.EXE` and `UFO2P.EXE`. They are not a later patch. The installer
  (`INSTALL/GSETUP.EXE`) and the launcher name only `tacexe/tacp.exe` and `ufoexe/ufo2p.exe`; how
  the "4" programs were meant to be used was not found.

## Open questions

1. Where the reported beta "groups of 2-5, swarm and retreat" behaviour comes from, given that the
   squad code is the same. Candidates: the learned files (beta keeps learning across games), the
   scenario data, unit stats, or code outside the AI range. Testing would need the beta run in
   DOSBox with factory-equivalent files.
2. The beta-only real-time block in the main tick (`0x75970`, `0x75408`, `0xA3190` beta) and the
   global behind it (`0xE6D68` v1.0).
3. What command 0x29 does (issued by v1.0 `0x9C868` with up to six unit numbers). The command
   handler is `0x3D9E4` (it reads the queue that `0x21008` fills). Command 0x29 calls `0x60720`
   for each unit given; that routine was not read. Command 0x1B sets a unit's individual control
   (+0x46C), so after a give-up the release puts its members back under the squad.
4. Unit fields met here and not identified: +0x2A8 and +0x2A9 (set by the behaviour routine
   `0x667EC`; +0x2A8 also stops the +0x28A countdown), +0x2BC (action state), +0x2BD (hyperworm
   target check).
5. The pause, more of it (release, v1.0 addresses). It runs down in `0x655D0` by 1 every other
   tick at speed 1, 1 per tick at speed 2 and 2 per tick at speed 4, and not while +0x2A8 is set.
   The reactions it holds back are turning ones: `0x6EF10` turns the unit towards the unit in
   +0x256 unless it has a target (+0x28E) it can see, and `0x6EE20` finishes a turn step (in
   turn-based it also changes +0x5A). Firing is not held back. They also never run for a unit
   under individual control (+0x46C), with or without a pause; OpenApoc does not copy that. The
   pause applies to the player's units too (the commands come from the player as well);
   OpenApoc gives it to the AI's units only. So it does not explain OpenApoc's open "unit aims
   but never fires" issue ([battle-ai-spec.md](battle-ai-spec.md), section 11).
6. Whether the beta data files differ in ways that matter for the AI (unit stats, scenario
   values). Only the programs were compared.
