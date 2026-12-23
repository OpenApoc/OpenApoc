# First infestation and alien life cycle: behaviour of the original game (CD v1.0)

Clean-room behaviour notes, written from analysis of the original executables. They contain no
original code, decompiler output or disassembly; the raw analysis artifacts stay in the private
reverse-engineering workspace and must not be copied into OpenApoc. Function and data addresses
refer to the city executable converted to ELF (code at 0x10000, data at 0xD0000), for re-checking
only.

## Source

- Build: X-COM: Apocalypse CD "XCOM APOC V1.00 25 June 1997".
  - `UFO2P.EXE` SHA-1 `6be861d611548f5a00b0b3bc49a82ed29d25fd4a`
- Analysed 2026-12-01 with Ghidra 12.0.4 headless on the `le2elf.py` conversion.
- Checked against the patched GOG build on 2026-12-02 (`UFO2P.EXE` SHA-1
  `e7488bf3de2efeaa3c1c72d3763eeeb35f727c56`, the program the GOG install runs): its data object is
  byte-identical to v1.0 apart from pointers into the moved code, so every table here is the same,
  and every routine this spec relies on has the same logic (the GOG build was recompiled, so the
  instructions differ but not what they do). Everything in this spec holds for both builds.

## Terms

- Tick: 1/36 of a game second (the city clock counts 36 ticks per second).
- Species order used by every per-species table below: egg, brainsucker, multiworm, hyperworm,
  chrysalis, anthropod, skeletoid, spitter, popper, megaspawn, psimorph, queenspawn, overspawn,
  micronoid. This is the same order as OpenApoc's `CrewData`.
- `random(n)`: the game's RNG returns a uniformly distributed integer in `0..n` inclusive.
- A building record is 0xE2 bytes and is identical in memory and in `UFODATA/CITYMAPn.BLD`. Bytes
  0xD4..0xE1 are the building's alien counts, one unsigned byte per species, in the order above.

## Rules at a glance

Each line is detailed in the section given. "d" is the difficulty, 0..4.

- **New game (1)**: city map d + 1. After the first base is placed, one random building whose
  owner is not hostile to X-COM gets 1..d/2+2 brainsuckers and 1..d/2+3 anthropods. It is found
  within the hour (9) and is the first mission.
- **UFO stock and incursions (2, 3)**: 9 Probes and 9 Scouts in week 1, production by weekly table.
  The first incursion fires 10-12 h after the start and is always 3 Scouts infiltrating with 2
  Probe escorts; later ones come 24 h to about 72 h apart.
- **Infiltration (4)**: a Scout picks a random building at least 10% intact within 30 tiles
  (20 diagonally) of its gate and drops 3 eggs, 2 brainsuckers, 2 multiworms, 1 anthropod and
  5 spitters, species by species, each count capped at 100. At an X-COM base it starts a base
  defence instead.
- **Hourly growth and movement (5, 6)**: in place and in species order; groups of at least 3
  movers may move to one of the first 15 intact buildings within 14 tiles.
- **Battles (7)**: aliens join in species order up to 36 aliens and 60 units and leave the
  building. Guards come when the owner and X-COM are hostile, civilians by hour, building size,
  function and unit count; raids bring no aliens and set the owner to -60. The map size comes
  from a per-map table by unit count. Units deploy by placement group and spawn type, X-COM from
  one map edge and defenders far from it; units that find no spot are left out.
- **After a battle (11)**: aliens that fought are gone whatever the result; any left in the
  building move together to one neighbour.
- **Takeover (8)**: one organisation checked every 5 minutes (each every 5 hours); taken over if
  random(100) < infiltration - 100. Infiltration rises hourly by S / (42 - d) (12).
- **Detection (9)**: 5 buildings examined every 5 minutes; value from species and function
  weights, x100 on day 1 before 16:00, halved for alien-friendly or X-COM-hostile owners and
  again for taken-over ones;
  detected if random(100) < value - 10.
- **Known bases (10)**: aliens moving, dropped or pushed into an X-COM base's building may make
  the base known (5% per alien), which lets a later attack-base UFO target it.
- **Difficulty (12)**: also scales battle units' stats (+4 d % health, speed, stamina, reactions,
  better aim, +16 d % natural armour; not the Corporate Boss).

## 1. New game: one building starts infested (the first mission)

- The new-game routine (0xB94C0) loads the city map and its `.BLD` building file, initialises the
  alien side (0x6CDD0), sets the date to Tuesday 7 March 2084, week 1, 12:00:00, and runs one
  weekly UFO production step (see 2).
- The `.BLD` files carry no aliens: all five `CITYMAPn.BLD` files on the CD have zero aliens in
  every building (68, 78, 84, 96 and 109 buildings).
- **Seeding (v1.0 0x15400, GOG 0x15620; corrected 2026-12-02).** The routine that places the
  player's first base and its starting vehicles ends by seeding one building:
  - pick a random building; repeat while its owner's relation towards X-COM is negative;
  - brainsuckers = random(difficulty / 2 + 1) + 1, i.e. 1 .. difficulty / 2 + 2;
  - anthropods = random(difficulty / 2 + 2) + 1, i.e. 1 .. difficulty / 2 + 3;
  - nothing else. By difficulty 0..4: brainsuckers up to 2, 2, 3, 3, 4; anthropods up to 3, 3,
    4, 4, 5.
  - The building is picked after the base is placed, so in principle it can be the base's own
    building (X-COM's relation to itself is not negative).
- This building is the first mission. Its aliens exist from noon on day 1, so the day-one
  detection boost (9) makes it detected within about an hour, long before the first UFO
  incursion (3). The aliens the first UFOs drop off (4) make up the later missions.
- Earlier versions of this spec said no building starts infested. That was wrong: the search for
  code writing alien counts missed this routine's indexed writes, and the routine was then
  mislabelled. Players' reports (brainsuckers and anthropods only in the first mission, more on
  harder levels) are what led to finding it.
- The ways a building's alien counts change later in the game are: a UFO infiltration deposit
  (4), hourly growth (5), hourly movement (6), and battle outcomes.
- City map choice (0x14854): the map files are `UFODATA\CITYMAPn` and `CITYMAPn.BLD` with
  n = difficulty + 1 (difficulty 0..4, global 0xE0C9C). The choice is fixed by difficulty, not random.

## 2. Alien UFO stock

- The alien side keeps a stock count for each of the 10 UFO types (index 0 = Probe, 1 = Scout, then
  upward; same order as the extractor's UFO crew tables). It is cleared at new game.
- Once per week (and once at new game, see 1) each type's stock grows by the production table entry
  for the current week (week index clamped to 0..15), then is capped:
  - Cap per type: 15, 15, 6, 6, 6, 6, 6, 6, 4, 2.
  - Week 1 production: 9 Probes, 9 Scouts, nothing else. Later weeks add larger types (table at
    data 0xF3980, 16 weeks x 10 types).
- So the first incursion of a new game draws on a stock of exactly 9 Probes and 9 Scouts.

## 3. Incursion timing and choice

- Timer at new game: 10 hours + `random(7200)` seconds (1,296,000 ticks + 36 x random(7200)). The
  game starts at 12:00, so the first incursion fires between 22:00 and 00:00 on day 1.
- Timer after every incursion attempt: 24 hours + `random(2820)` minutes + `random(3600)` seconds,
  i.e. 24 to about 72 hours.
- Choosing what launches:
  1. Week row = current week - 1, clamped to 0..19. Column = `random(9)`. The cell gives a
     category (table at data 0xF3AC0, 20 x 10 entries).
  2. Category selects a range of the 45-entry wave table (data 0xDC758): category 1 -> waves 20..29,
     category 2 -> waves 30..39, category 5 -> waves 40..44, anything else -> waves 0..19.
     Weeks 1-3 have only the "anything else" category (3) in every column.
  3. Each wave lists up to three UFO types, a count for each, and a mission per slot. The first wave
     in the range (lowest index) whose every required count is <= the current stock is chosen, and
     its counts are subtracted from the stock. If no wave qualifies, nothing launches.
- Mission codes in the wave table: 7 = infiltration (primary), 11 = escort; waves 20..29 use 5,
  waves 30..39 use 8, waves 40..44 use 10 (the remaining primary missions; OpenApoc's hand-written
  `ufo_incursions.xml` mirrors this table, e.g. its I19 = wave 18).
- In OpenApoc's terms, matching the XML against the tables: category 1 / code 5 = Attack (its
  incursions A1..A10 = waves 20..29), category 2 / code 8 = Subversion (S1..S10 = waves 30..39),
  category 5 / code 10 = Overspawn (O1..O5 = waves 40..44), everything else = Infiltration
  (I1..I20 = waves 0..19). A code-5 slot inside another wave is OpenApoc's `attackList`. Each wave
  record also has 18 bytes of per-slot parameters that were not decoded.
- With a week-1 stock (9 Probes, 9 Scouts) every wave 0..17 needs a larger UFO type, so the first
  incursion is always wave 18: 3 Scouts on infiltration, escorted by 2 Probes.
- Difficulty does not enter any step of this.

## 4. Infiltration deposit

- When an infiltrating UFO reaches its target building, for each species with a non-zero entry in
  the UFO type's deposit crew row, that many aliens are added to the building (each species count is
  capped at 100), and after each species is added the building's movement check (6) runs once.
- Deposit crew per UFO type (data 0xDD0EC, the extractor's `crew_ufo_deposit`), first two types:
  - Probe: 1 brainsucker, 1 anthropod, 2 spitters.
  - Scout: 3 eggs, 2 brainsuckers, 2 multiworms, 1 anthropod, 5 spitters (13 aliens).
- So the first incursion of a game puts up to three Scout loads (39 aliens, before any spreading)
  into the city on the evening of day 1. The probes escort and do not deposit in this wave.
- Mission codes reach the UFO through a per-code profile (table 0x12D94E, stride 0x94, +0 = vehicle
  mission type): code 5 -> type 1, 7 -> type 3, 8 -> type 2, 10 -> type 5, 11 -> type 0. For UFO
  type 10, code 9 becomes 10 on a `random(100)` roll above 50.
- When a UFO spawns (0x6DA88), its target is set by mission type: 1 -> the building precomputed for
  its gate (0xD5072), 2 -> 0x702E4 (an X-COM base known to the aliens, 10), 3 -> 0x70140 (the
  infiltration target below; none found -> type 0), 4 -> 0x70A2C, 5 -> 0x70E6C, anything else ->
  the default flight 0x3B724 (escorts).
- So in OpenApoc's terms: Attack waves (code 5) go for a per-gate building, the waves OpenApoc calls
  Subversion (code 8) attack an X-COM base the aliens know about, and Overspawn waves (code 10) use
  0x70E6C. What a code-8 UFO does when no base is known was not analysed.

### Infiltration target (0x70140)

- Chosen once, when the UFO spawns at its dimension gate, from the UFO's spawn position. Neither
  this choice nor gate placement looks at X-COM bases (the gate routines do not read the base
  table).
- Candidates: every city building whose centre is at distance < 61 by the metric
  `2 x max(|dx|, |dy|) + min(|dx|, |dy|)` (tiles). That reaches 30 tiles along an axis and 20 tiles
  diagonally (an octagon). The owner is not checked: any organisation, including X-COM, the
  government and alien-friendly owners.
- A candidate must be at least 10% intact: the sum of the `value` of the general scenery
  (tile type 0) over the building's footprint, levels 0..9, x10, must not be below the building's
  original structure value (GOG 0x70B70). The original computes that value the same way at new
  game (GOG 0x14FC0) and keeps it in the building record (+0x0C); the numbers stored in the .BLD
  files are overwritten and differ for 14 of the 68 buildings of city map 1. The footprint runs
  from x0 to x1 and y0 to y1 inclusive, and a building's centre is x0 + (x1 - x0) / 2.
- Each candidate gets a `random(100)` score in building order; the first candidate is taken, then
  replaced by any later one with a strictly higher score. In effect a near-uniform random pick
  (ties favour earlier buildings).
- The UFO flies to a point above the building's centre. If no candidate exists the UFO is left
  with no mission and falls back to its default flight routine (random waypoints; not analysed).
- On arrival, if the building holds an active X-COM base the UFO does not deposit: a base defence
  battle starts instead (see "Base defence started by a UFO" below). Otherwise the deposit in this
  section happens.
- Adding aliens to a building that holds an X-COM base also gives a `random(100) < 5` chance that
  the base becomes known to the aliens (10). In practice the deposit never reaches a base building
  (previous point), unless the two base lookups involved disagree (not analysed).
- Consequence for the first mission: as the target can be any building near a gate, a Scout can
  pick the building holding the player's base, in which case the first mission is a base defence
  rather than a raid on an infested building.

### Base defence started by a UFO (0x3A910 -> 0xAC08C -> 0xAC348 -> 0xAE218)

- Two arrivals start one: an infiltrating UFO whose target building holds an active X-COM base
  (above), and a UFO on vehicle mission type 2 arriving at a base known to the aliens (10). In
  both, the UFO's mission is marked finished and no aliens are put into the building.
- The attackers are the UFO type's **deposit crew** (the same table as the deposit), leaving out
  eggs, chrysalises and queenspawn. They are spawned species by species in species order while the
  battle has fewer than 60 units and fewer than 36 aliens. Aliens already in the building are not
  used, and the building's counts do not change.
- For the first incursion this means a Scout brings 2 brainsuckers, 2 multiworms, 1 anthropod and
  5 spitters (10 aliens). A Probe would bring 1 brainsucker, 1 anthropod and 2 spitters.
- The routine also serves other base defences: when the attacker is a human organisation (a raid
  queued by 0x92470 and started by 0x99E04 one game minute later), human guards are spawned instead
  (0xAEDB0, not analysed).

## 5. Hourly growth (0x6F3A8)

Runs once per game hour, for every building, species by species:

- Each alien of a species "grows" if `random(100) < chance` (so 20 means 20/101). Per-species chance
  (data 0xDEEFE): egg 20, brainsucker 20, multiworm 12, hyperworm 12, chrysalis 12, anthropod 2,
  skeletoid 2, spitter 2, popper 2, megaspawn 2, psimorph 2, queenspawn 0, overspawn 0,
  micronoid 20.
- What growing aliens become (all that grew this hour, n):
  - egg -> n multiworms.
  - brainsucker -> removed; the building owner's infiltration rises by
    n x organisation infiltration speed x building-function infiltration speed, capped at 200.
  - multiworm -> 4n hyperworms.
  - hyperworm -> n chrysalises.
  - chrysalis -> one `random(100)` roll for the whole group: < 20 brainsuckers, < 60 anthropods,
    < 80 spitters, otherwise poppers (n of that species).
  - micronoid -> n brainsuckers.
  - every other species -> removed (they leave or die).
- After the species pass, each queenspawn in the building adds one egg.
- The pass changes the building's counts in place, one species at a time, in species order (the
  count is read when that species' turn comes). So aliens created earlier in the pass roll again
  later in the same hour: multiworms hatched from eggs, hyperworms from multiworms, chrysalises
  from hyperworms, and anthropods, spitters and poppers from chrysalises (which then face their
  removal chance). Brainsuckers come before all of their sources (chrysalis, micronoid) and wait
  until the next hour. Eggs laid by queenspawn are added after the pass, so they wait too.
  Example: in one hour an egg can become a multiworm, then 4 hyperworms, then chrysalises.
- Counts are single bytes and this pass does not cap them, so a large result (e.g. 64 or more
  multiworms growing into 4 hyperworms each) wraps around past 255.
- The brainsucker rise uses only the organisation and building-function tables; the per-species
  infiltration table (0xF3D78) is not used here.
- Brainsucker lifetime consequence: with a 20/101 chance per hour, a lone brainsucker survives
  h hours with probability (81/101)^h (about 41% at 4 h, 17% at 8 h).

## 6. Hourly movement (0x6F7F8)

Runs once per game hour for every building (after growth), and once after each species of a
deposit:

- One bonus roll `random(30)` is shared by all species. For each species,
  moving = count x (move percent + bonus) / 100, rounded down. Move percent per species
  (data 0xE0D0C): egg 40, brainsucker 40, multiworm 33, hyperworm 33, chrysalis 0, anthropod 33,
  skeletoid 33, spitter 33, popper 33, megaspawn 0, psimorph 0, queenspawn 0, overspawn 30,
  micronoid 30.
- If fewer than 3 aliens in total would move, nothing happens.
- Target (0x6F5E4): up to 15 other intact buildings whose centres are within 14 tiles of this
  building's centre on both x and y (|dx| <= 14 and |dy| <= 14; a square, not a diamond), one
  picked at random. The 15 are the first matches in building order; the pick is `random(n - 1)`,
  uniform. A centre is x0 + (x1 - x0) / 2, likewise for y. No candidate -> no move.
- Chance to move: `random(100) < 15 + 3 x total`, or `35 + 3 x total` when the owner of the
  building the aliens are leaving has been taken over by the aliens (see 8), or its relation towards
  the Aliens organisation is at least 75 (OpenApoc's "Allied"). Only the source building's owner
  matters; the target building's owner is not checked.
- On a move, every species' moving amount goes from this building to the target together.
- Moving into a building that holds an X-COM base does **not** start a base defence. The aliens
  are added to the building like anywhere else, and the base becomes known to the aliens (10) if
  `random(100) < 5 x total moved`.

## 7. Battle spawn from a building (0xAE218)

- Micronoids in the building are converted into brainsuckers before spawning.
- Aliens are spawned species by species, one at a time, while the battle has fewer than 60 units
  and fewer than 36 aliens; each spawned alien is removed from the building count. They are not
  put back after the battle (11).
- The battle program places every unit of that list on the map (TACP GOG 0x14EA0 loads
  `scenario/unit.dat`, 0x14F60 copies each non-empty record, 0xA43B0 deploys). It does not
  filter by species. A unit that still has no spot after the fourth placement pass is removed
  from the battle (details in "Battle set-up" below); removed units of the player's own side are
  counted, most likely for an on-screen message. A removed unit is written back as an empty
  record in `scenario/unitr.dat`, so a removed alien is lost like any other alien that took part
  (11). Because the map grows with the number of units (below), this should be rare, but on a map
  with few enemy spawn blocks some aliens can be missing from the battle. How often it happens
  could only be measured in the original game.

### Battle set-up in a building (GOG build, 0xACDC0)

Checked on 2026-12-02 in the patched GOG build; GOG addresses.

- **Order.** The city program adds units in this order: X-COM agents, aliens, guards, civilians.
  - X-COM agents: at most 36 (GOG 0xAD630).
  - Aliens: as above.
  - Guards and civilians: see below.
  - The battle holds at most 60 units. Only after every unit is added does the city program pick
    the map size and build the map (0xB0F70).
- **Guards** (0xAF7A0): added only when the building's owner and X-COM are hostile (relation
  <= -50 in either direction) or for battle kinds 3 and 4. The count is the owner's average guards
  x (75 + random(50)) / 100, at most 20.
- **Civilians** (0xAF130), battle kinds 0, 2, 3 and 4:
  - Start with a time score by game hour: 6 for hour 12, 3 for hours 9..15, 1 for hours 6..18,
    and 0 otherwise.
  - Add a building score from the building's u16 at +0x0C (most likely its population): +1 above
    250, +2 above 500, +3 above 750, +4 above 1000, +5 above 1500, +6 above 2000.
  - Scale the total by building function, rounding down:
    - x 125% for functions 1, 4, 6, 9, 11, 12, 14, 28, 35 and 50;
    - x 25% for 2, 5, 18, 19, 20, 22, 23, 32 and 33;
    - x 75% for 3, 7, 8, 10, 15, 21, 25, 26, 27 and 30;
    - x 0 for 36 and 37;
    - unchanged for the rest.
  - Civilians = (number of non-civilian units) x P / 100, at most 20, where P is entry
    (score x 9) / 15 of the table 0, 15, 30, 45, 60, 75, 90, 100, 120, 150 (data 0x130730).
- **Map size** (0xB44C0): n = non-civilian units + civilians / 2 (X-COM agents included).
  - n < 15 picks size 0, n < 30 size 1, anything else size 2.
  - Each battle map has a table of four sizes in chunks, x by y by z (data 0xDFFBC, 0x30 bytes per
    map, indexed like the map name list at 0x1303E0); size 3 is not used by this rule.
  - Examples for sizes 0 / 1 / 2: 06OFFICE 3x2x1 / 3x2x1 / 3x3x1, 14ACNORM 2x2x1 / 3x2x1 / 3x3x1,
    28SLUMS 1x1x1 / 1x1x1 / 1x2x1.
- **Units per battle kind** (0xACDC0):
  - kinds 0 and 2 (alien mission): agents, the building's aliens, guards if hostile, civilians
    (and, for a kind-2 battle at a building of status 4, one extra routine, 0xAF450, not analysed);
  - kind 3 (raid): first the owner's relation towards X-COM is set to -60 if it is higher, then
    agents and guards only. **No aliens and no civilians**, even if the building holds aliens;
  - kind 4: like kind 3, plus the guards of a second organisation;
  - kind 1: agents and the UFO's crew; kind 5: the base's agents and the attackers;
  - alien-dimension buildings: agents and the aliens from the building-function table
    (0x130500, GOG 0xAEAB0).
  - The battle only starts if there is at least one unit besides the player's agents (an alien or
    a guard). Otherwise nothing happens, apart from the relation penalty of section 12 for
    kind 0.
- **Placement** (TACP 0xA43B0). Spawn blocks are the map's line-of-sight blocks with the spawn
  fields OpenApoc already extracts: spawn type, priority, large units, walkers.
  - **Placement groups** (unit record +0x6E, set by the city program): 0 = attackers entering
    from the map edges (X-COM agents on a mission, a UFO crew attacking a base), 1 = aliens in a
    building or a downed UFO, 2 = guards, civilians, and X-COM agents defending a base. Each pass
    places group 0, then 1, then 2.
  - **Picking a block:** for each unplaced unit, a block of the unit's spawn type is picked at
    random, weighted by spawn priority. Only blocks with a priority above 0 take part, and only if
    they allow the unit's size and movement and a trial placement succeeds. If no block of its own
    type qualifies, the other spawn types are tried in turn.
  - **Entrance edges:** each attacking side gets one map edge: a random start in the order north,
    south, east, west, taking the first edge the map allows (building.dat entrance flags). With
    more than four attacking sides, corners are used too.
  - **Edge rules:** an attacker's block must lie within 6 tiles of its edge and inside the map's
    entrance level range. With more than one attacking side it must also keep 6 tiles from the
    corners. A defender's block (groups 1 and 2) must start more than M tiles from every edge in
    use, inside the entrance level range. M = max(6, half the smaller map side) + 6 with one
    attacking side, and 12 otherwise. Later passes drop the edge rule.
  - **Occupation:** a block, and the blocks in its neighbour list, must not already hold another
    side's units.
  - **Spot inside a block:** up to 25 tries, each scanning from a random tile towards the block's
    far corner; the last try scans the whole block. A spot must be inside the map, standable, free,
    and not overlap another unit.
  - **Standable** (TACP 0xA3A10, with the large-unit part of 0xA3B60; GOG build, read 2026-12-09):
    every tile of the unit's footprint at its level must hold no feature (map cell byte 3), and a
    ground part that is a floor (map part record +0x47) whose movement cost (+0x4F) is not 255. A
    tile with no ground and no feature is accepted only for a flyer. Inner tiles of a 2x2x2 unit:
    the upper level must hold no ground and no feature, and no left or right wall may run inside the
    footprint. So no unit ever starts on top of crates or other features (the tile above a feature
    has no ground), nor inside a feature's tile; only flyers start in mid-air.
  - **Squads:** squadmates (same side and squad) then go into the same block or its neighbours.
  - **Passes and dropping:** up to four passes. Units still unplaced after the fourth pass are
    removed. A removed X-COM agent simply stays where it was: the city program skips empty result
    records, so the agent is unaffected. If no X-COM agent could be placed, the battle is called
    off with a message. Removed aliens, guards and civilians are lost.

## 8. Organisation takeover (0x6FD9C)

- Every 5 game minutes one organisation is checked, cycling an index from 2 to 61 and back to 2;
  only indices 2..26 are real organisations, so each is checked once every 5 game hours. X-COM (0)
  and the Aliens (1) are never checked.
- A not-yet-taken-over organisation is taken over if `random(100) < infiltration - 100`, where
  infiltration is the value that rises every hour (12; capped at 200). Below 101 it cannot happen; at
  200 the chance is 100/101.
- On takeover: infiltration is set to 200, the organisation is marked as taken over, its relations
  with the Aliens become +100 both ways and with X-COM -100 both ways, relations between it and every
  other taken-over organisation become +90 both ways, and the takeover screen is shown.
- New game clears every organisation's taken-over mark.

## 9. Detection of infested buildings (0x6F964)

This decides when the player learns about aliens in a building, and so when the first mission
becomes available.

- Runs every 5 game minutes (from 0x4AB04, right after the takeover check), only while the human
  city is the current map.
- A cursor walks the building table in order and wraps at the end; it carries over between runs.
  Each run examines up to 5 buildings and stops early after a detection. With 68, 78, 84, 96 or 109
  buildings (city maps 1-5), each building is examined about every 68, 78, 84, 96 or 109 minutes.
- A building whose detection cooldown (building +0xBC) is not zero is skipped (it still counts
  towards the 5).
- Reported species: going through the species in order, for the k-th species present (count > 0),
  `random(100) < 100 / k` (integer division) makes it the reported species, replacing any earlier
  pick. This is a near-uniform choice of one present species. If no species was picked (at most a
  1/101 chance) nothing is detected.
- Detection value V = sum over species of count x species weight. Species weights (data 0xE0CD0):
  egg 1, brainsucker 1, multiworm 3, hyperworm 1, chrysalis 1, anthropod 3, skeletoid 3, spitter 3,
  popper 2, megaspawn 10, psimorph 8, queenspawn 20, overspawn 1, micronoid 0.
- Day-one boost: in week 1, on the starting weekday, before 16:00, V is multiplied by 100. It
  makes the building seeded at new game (1) detected within about an hour of the start.
- V = V x (building function weight - 2 x difficulty) / 100, rounded towards zero. Function weights
  are at data 0xF3CB0 (49 entries, the same values as OpenApoc's
  `buildingFunctionDetectionWeights`). Difficulty is 0..4.
- Then V is halved once if the owner's relation towards the Aliens is at least 75, or otherwise
  once if the owner's relation towards X-COM is at most -50 (never both). It is halved again if
  the owner has been taken over (8). Halving rounds towards zero.
- The building is detected if a species was picked and `random(100) < V - 10`.
- On detection:
  - the building's cooldown is set to 360; it drops by 1 every game minute, so the building is not
    examined again for 6 hours (0x49B4C; it drops 5 per minute while 0xD5064 is set, meaning
    unknown);
  - the building's entry in a per-building table (0x170EBC, 10 bytes each) gets state 2 and the
    reported species;
  - the alien incidents score drops by 30 (score category 2);
  - the alert screen opens (0xB71B4), then something is done at the building's centre
    (0x63A00 / 0x2AE1C; likely a map marker or centring the view, not analysed).
- There is no forced detection: not for the first detection of a game, and not for buildings
  owned by X-COM. Detection never starts a base defence.
- Worked example: one Scout deposit (3 eggs, 2 brainsuckers, 2 multiworms, 1 anthropod, 5 spitters)
  gives V = 3 + 2 + 6 + 3 + 15 = 29. In a building with function weight 100 at difficulty 2:
  29 x 96 / 100 = 27, so the chance per examination is `random(100) < 17`, 17/101. On city map 3
  (84 buildings) that is one examination every 84 minutes, about 8 hours on average before
  detection, before growth and movement change the counts.
- The first alert of a game is the building seeded at new game (1): with the day-one boost its
  V is in the hundreds, so it is detected at its first examination, within about the first hour
  (in OpenApoc's headless run with these rules: 12:10 on day 1). The worked example and the
  measurement below apply to the Scout drop-offs that follow.
- Scout drop-offs are found later: in 12 seeded headless runs of OpenApoc with these rules but
  without the new-game seeding (difficulty 0, city map 1 with 68 buildings, so each building is
  examined every 68 minutes) the first Scout building was found 10 minutes to 18 hours after the
  first deposit, about 2 hours in the median.

## 10. X-COM bases known to the aliens

- Each X-COM base has a "known to the aliens" flag (a u16 at 0xD96EA + base x 0x2BE). It starts at
  0 and is only ever set to 1:
  - when aliens move into the base's building (6): `random(100) < 5 x total moved`;
  - when aliens are added to the base's building by a deposit (4): `random(100) < 5`;
  - when the after-battle routine 0xB32AC moves all aliens out of a building (0x6F738, 11) into the
    base's building: per species, `random(100) < 5 x count`.
- 0x705A8 answers "does this building hold a base the aliens know about?" It is true for an
  active base whose flag is set, or for any active base while the global 0xE0CC0 is non-zero.
  No instruction sets 0xE0CC0 to a non-zero value (its built-in value is 0); a UFO reaching a
  known base resets it to 0. The incursion choice forces category 2 while it is non-zero (3).
- Vehicle mission type 2 (mission code 8; target rule 0x702E4, not analysed in full) looks for
  known bases. On arrival at a known base the UFO starts a base defence (4, "Base defence started
  by a UFO").
- So aliens spreading into the player's base building do not attack it directly. They can make
  the base known, which lets a later mission type 2 UFO attack it.

## 11. After a battle at a building (0xB32AC)

- After a battle the city program reloads its own saved state, reads the battle's result files
  (`scenario/objectr.dat`, `unitr.dat`, `diplor.dat`; 0xB1DC0), applies agent results
  (0xB21A8, 0xB27B4) and then runs 0xB32AC.
- Scenario type (global 0x244024, set before the battle by 0xAFF9C from the battle kind passed to
  0xAC08C): kinds 0, 2 and 4 -> 1 (building mission), kind 3 -> 4 (another building mission),
  kind 5 -> 2 (base defence), kind 1 -> 3 (UFO). Where the kinds come from (GOG callers of
  0xACB00, checked 2026-12-02):
  - kind 0: the building screen's mission button, at a building at least 10% intact (in the alien
    dimension also the other button). OpenApoc's Exterminate button.
  - kind 2: agents that have all arrived at a building whose detection cooldown is running, i.e.
    after an alert, once the player confirms the "commence mission" prompt.
  - kind 3: the building screen's raid button in the human city, at a building not owned by X-COM.
    OpenApoc's Raid button.
  - kind 4: a kind-2 battle at a building whose status (9) is 3; not analysed further.
  - kind 1: a downed UFO. kind 5: base defence.
- First, always: the battle's mission score (returned by the battle) is added to score category 0
  (tactical missions).
- Building mission in the human city (type 1 or 4), whether the player won or not:
  - if the building's owner is not X-COM: the owner loses 50 x D funds, where D is a value the
    battle returns (not identified; likely damage to the building or civilian casualties), and
    its relation towards X-COM changes by 0 for D <= 50, -(D - 50) / 20 for D <= 250, and
    -10 - (D - 250) / 50 above that (at least -50), with the usual knock-on effect on other
    organisations (0x5FAF0);
  - **every alien still counted in the building moves, all together, to one neighbouring
    building** chosen by the movement target rule (6: up to 15 intact buildings within +/-14
    tiles, one at random). There is no chance roll and no minimum. If there is no candidate they
    stay. Moving into a base building can make the base known (10);
  - type 1 only: if the building's entry in the per-building status table (9) is set, it is
    cleared and the building's detection cooldown is set to 0.
- Aliens that took part in the battle are never put back. Spawning removed them from the
  building (7) and no code after the battle adds aliens to any building, so survivors of a lost
  or abandoned battle simply vanish. Only the aliens the spawn limits left behind remain, and
  those relocate as above.
- Consequence for the first mission: one raid clears the building whatever the result, unless
  it held more aliens than the spawn limits allow, and then the leftovers turn up next door.
- Base defence (type 2): if the player won, X-COM loses 50 x D funds; otherwise the base is lost
  (0x705F8, 0xB3114; not analysed).
- Alien-dimension building won (type 1 or 4 there): score category 7 gets an amount per building
  function (table 0x1304D8); function 2 changes relations involving organisation 24; function 7
  sets the global 0xF3C78. Not analysed further.

## 12. Difficulty

Every read of the difficulty global (0xE0C9C, 0..4) in the city program and of the copy the battle
program gets was listed and checked on 2026-12-02 in the patched GOG build. Addresses in this
section are GOG addresses, because the v1.0 equivalents of most of these routines were not looked
up. Rules 2 to 8 and 11 never read difficulty: the UFO stock, the incursion timer and wave choice,
infiltration targets, the deposit, growth, movement, the takeover roll and the after-battle
handling are the same at every level. The number of aliens in a battle does not depend on it
either (7). Where difficulty is used:

- **City map**: difficulty + 1 (1).
- **First infested building**: 1..difficulty/2+2 brainsuckers and 1..difficulty/2+3 anthropods
  (1).
- **Detection**: V is scaled by the function weight minus 2 x difficulty (9), so detection is
  slower at higher levels.
- **Infiltration rise** (hourly, GOG 0x6FD20; this is the "raised by brainsuckers" value of 8):
  - an organisation that has been taken over is set to 200;
  - for every other organisation, the value rises by S / (42 - difficulty), rounded towards zero,
    where S is the sum over its buildings of aliens x species infiltration speed x building
    function speed x organisation speed (v1.0 0x6FC34);
  - then it drops by 1 on odd hours;
  - the result is clamped to 0..200.
  Higher difficulty therefore means faster infiltration and earlier takeovers.
- **Battle unit stats**: the city program builds the whole unit list of a battle itself (GOG
  0xAE410). That list holds the aliens, guards and civilians, 60 records of 0x92 bytes at 0x241D98,
  and is written to `scenario/unit.dat`. The battle program uses the same rule for units created
  during the battle (TACP GOG 0x1F9E0); the city passes difficulty to it in `scenario/scenario.dat`.
  Each stat is rolled from the agent type's base and range as usual, then scaled for every agent
  type except the Corporate Boss (type id 21). Divisions round towards zero:
  - health, speed, stamina and reactions: x (100 + 4 x difficulty) / 100;
  - accuracy: the stored figure (OpenApoc's 100 - accuracy) is multiplied by
    (100 - 4 x difficulty) / 100, so units aim better at higher levels;
  - psi energy: x (100 + 2 x difficulty) / 100, at most 100;
  - psi attack: x (100 + difficulty) / 100, at most 100;
  - psi defence: (value + 2 x difficulty) x (100 + difficulty) / 100, at most 100;
  - armour, all six locations, for types that have natural armour: x (100 + 16 x difficulty) / 100;
  - strength, bravery and the remaining fields are not scaled.
  At difficulty 0 nothing changes. At difficulty 4 health, speed, stamina and reactions are 16%
  higher, the accuracy figure is 16% lower, and natural armour is 64% higher.
- **Battle equipment**:
  - Units with an inventory get a weapon tier from the tactical score compared with a threshold
    row chosen by difficulty (TACP GOG 0x25370; the city's 0xADE30 is the same idea).
  - Units without an inventory get one of their type's five built-in sets, chosen by a roll of
    0..14 + difficulty (TACP GOG 0x250E0: below 5 gives set 1, 5..8 set 2, 9..11 set 3, 12..13
    set 4, otherwise set 5). For every alien the five sets are the same, except anthropods and
    skeletoids, which have inventories and so probably take the score path.
- **Equipment unlocks**: GOG 0x98180 runs with the score update. It sets nine flags, each once a
  score passes its threshold. The thresholds are in table 0xE0AD0 and drop with difficulty
  (first threshold 2000 at difficulty 0, 1000 at difficulty 4, doubling for each further flag):
  - Flags 0..3 use the tactical score (category 0). They gate soldier items 42, 50, 52 and 51
    (Devastator Cannon, Personal Disruptor Shield, Personal Cloaking Field, Personal Teleporter)
    in the built-in equipment sets (GOG 0xADBF0 -> 0xB4B20). Only sets 8..12 contain them, and
    only anthropods and skeletoids use those sets. Both species have inventories and are equipped
    from the score-based sets instead (0xADE30), so in practice these flags never change what
    aliens carry.
  - Flags 4..8 use score category 3 (UFOs shot down). They gate UFO equipment 44..48 (Small and
    Large Disruption Shield, Cloaking Field, Teleporter, Dimension Shifter): when a UFO is created
    (GOG 0x5D210) and in the loot of a won UFO battle (GOG 0xB3FA0).
- **Raiding a building with no aliens**: at battle start (GOG 0xACB00 -> 0xB4FA0), for battle
  kind 0, if the global flag 0xD5060 is clear (most likely "not in the alien dimension") and all
  13 species counts of the building are 0, the owner's relation towards X-COM changes by
  -(5 + difficulty), with the usual knock-on effect (0x5FAF0).
- **Diplomacy and money, not alien-related**: starting funds (new game), initial relations
  (GOG 0x99710), organisation raids on each other (GOG 0x92550, with a timer of
  80 - 2 x difficulty and a difficulty-biased roll in GOG 0x636D0), bribe requests and bribe cost
  (GOG 0x97170, 0x977F0).

## Open questions

- (Resolved 2026-12-02) Players remember the first mission as brainsuckers and anthropods only,
  more on harder levels. That is the building seeded at new game (1), not a UFO drop-off.
- How mission codes 5, 8 and 10 pick their targets (they come from categories 1, 2 and 5, which
  first appear in weeks 4, 5 and 7, so they do not affect the first mission).
- What a UFO does when it has no valid target: it falls back to a random-waypoint flight routine
  (0x3B724) that was not analysed.
- How code 5's per-gate building is precomputed when a wave is chosen (0x6CFB4): it involves the
  building owner not being taken over and a relation check, but the exact rule was not worked out.
- What a code-8 (attack a known base) UFO does when no base is known, and what 0x70E6C (code 10)
  and 0x70A2C (type 4, no known code) pick.
- Whether a UFO that returns to the alien dimension goes back into the stock (2); OpenApoc counts
  the UFOs physically present in the alien city, so for it a returning UFO is available again.
- Detection (9): what the per-building table at 0x170EBC means beyond "state 2 = detected", what
  the alert screen shows (the reported species?) and what its choices do, what 0xD5064 is, and whether anything other than 0x6F964 detects
  a building (e.g. agents or vehicles visiting, the alien detector).
- What happens to a UFO after it starts a base defence (0x59148), and what the original does when
  the base has no agents to defend it.
- The rest of the attack-a-known-base target rule (0x702E4, mission code 8).
- The base table layout: the "known" flag at base x 0x2BE + 0xD96EA falls at +0x2BE from the
  0xD942C record start, i.e. on the next record's first field. The record start may be off by a
  few bytes; recheck.
- Whether anything happens to aliens sitting in the player's base building other than detection
  (9) and the known flag (10).
- After a battle (11): what the battle's value D is, and what the base-defence loss path (0xB3114)
  does.
