# Battle AI: behaviour of the original game

Reverse-engineered behaviour notes, written from analysis of the original executables. They contain
no original code, decompiler output or disassembly; the raw analysis artifacts stay in the private
reverse-engineering workspace and must not be copied into OpenApoc.

Status: third pass, 2026-12-03. The architecture, the data files, the decision cycle, the model
maths (down to the numerics), every model input, all 23 actions, the settings, the enemy memory,
the danger map and the outcome grading are established. The item and psionic layers and the
morale states are described from the third pass; a few details remain, see "Open questions" below.

## Source

- Analysed in the patched GOG build, which is what players run: `TACP.EXE` SHA-1
  `48ef00969d8880a0a152de1b652853fa7ac27393`, `UFO2P.EXE` SHA-1
  `e7488bf3de2efeaa3c1c72d3763eeeb35f727c56`. Addresses below are GOG addresses unless marked
  v1.0.
- Checked against CD v1.0 (`TACP.EXE` SHA-1 `af32ccc371c153c514fb8e3cc80e765de380aef9`) with
  `compare_semantics.py`: every routine listed in "Addresses" has a v1.0 twin with the same data
  references and only the usual encoding differences. Exception still to check by hand: the
  squad decision routine calls its squad-swap helper 13 times in v1.0 and twice in GOG (open
  question 9).
- Compared with the pre-release "Second Beta" (TACP dated 12 June 1997) in
  [battle-ai-beta-comparison.md](battle-ai-beta-comparison.md): the model, the squad layer and
  learning are the same there; the release added limits (AI files per campaign, psionics and
  teleporters real time only, a full charge to teleport, the short stage list, a longer pause after
  an order) and safety checks. OpenApoc follows the beta on those limits; that document lists how.
- The GOG programs are byte-identical to `TACP4.EXE` / `UFO2P4.EXE` on the v1.0 CD.
- Data files examined: `TACDATA/BRAIN0.DAT`, `EXPER0.DAT`, `WEAPEXP0.DAT` from the CD image, and the
  `TACDATA/BRAIN.DAT`, `EXPERIEN.DAT`, `WEAPEXP.DAT` that the user's GOG install had written during
  play.

## Summary

The original's battle AI is a **learning statistical model**, not a set of hand-written rules.
Nothing like it exists in OpenApoc.

1. **Three data files carry what the AI knows.** The CD ships "factory" copies (`BRAIN0.DAT`,
   `EXPER0.DAT`, `WEAPEXP0.DAT`). A new game copies them to working files; every save stores the
   working files and every load restores them, so each campaign has its own AI that keeps learning.
   (The pre-release beta does none of this: its working files persist across games and loads, and
   so does OpenApoc's AI, see [battle-ai-beta-comparison.md](battle-ai-beta-comparison.md).)
2. **Two decision layers run every tick, for every side, civilians included.** A squad layer
   chooses one of 11 squad actions (explore, advance on an enemy group in six ways, withdraw to
   safety, two more actions against an enemy group, one squad-wide action). A unit layer chooses
   one of 12 individual actions, all of them changes the player could also make: stance,
   movement speed, behaviour settings, short moves (cover, retreat, return to start).
3. **Each candidate action is scored by a learned model.** For the situation (squad or unit
   statistics, the target enemy group, the danger along the way) the model gives the probability
   of three outcomes: bad, even, good. An action's value is its expected outcome (0 to 2).
4. **Selection:** 80% of the time the best-valued action; 20% a random action weighted by value.
   A running order is only replaced by one valued more than 1.5 times higher (squads) or 1.25
   times higher (units), or when its deadline passes.
5. **Every executed decision is logged with its situation.** When the order ends, it is graded by
   damage dealt against damage received while it ran (ratio below 0.58 bad, up to 1.71 even,
   above that good). Graded experiences are appended to `EXPERIEN.DAT` (the newest 10000 kept),
   and the model is rebuilt from them at the end of a battle, older experiences counting less.
6. **The AI keeps a memory of its enemies.** Each organisation remembers where and when it last
   saw each enemy and what weapons it carried. From that it builds enemy groups (clusters with an
   uncertainty that grows with time) and a per-area danger map weighted by how effective those
   weapons have proved against its own kind. Squads route around danger.
7. **Weapon effectiveness is learned too** (`WEAPEXP.DAT`): every hit updates a running average of
   damage done by that weapon against that armour and target class.
8. **Civilians use the same machinery** (they are organisation 27). They treat every
   non-civilian as a threat and cannot take the attack actions, so in practice they explore, keep
   away from danger and regroup.

## 1. Data files and the learning loop

| Working file (`TACDATA/`) | Factory copy | Size | Contents |
|---|---|---|---|
| `BRAIN.DAT` | `BRAIN0.DAT` | 555,900 bytes | The model: 25 "nets" of 22,236 bytes (section 3) |
| `EXPERIEN.DAT` | `EXPER0.DAT` | 114 bytes per record | Graded experiences: `EXPER0.DAT` holds 7884 of them, presumably from the developers' own testing |
| `WEAPEXP.DAT` | `WEAPEXP0.DAT` | 34,320 bytes | Two 17,160-byte weapon-effectiveness tables (section 7) |

- **New game** (UFO2P `0xBA360` calls `0xA61E0`): copies each factory file over its working file.
- **Save** (UFO2P `0xA5F40`, called from the save routine `0xA3BA0`): appends all three working
  files to the save game.
- **Load** (UFO2P `0xA6040`, called from the load routine `0xA49D0`): writes the three files back
  from the save.
- **Battle start** (TACP `0x14AF0`): fills both weapon tables with 50, then loads `WEAPEXP.DAT`.
  If `BRAIN.DAT` is missing it rebuilds the model from `EXPERIEN.DAT` and writes `BRAIN.DAT`;
  otherwise it loads `BRAIN.DAT`.
- **During the battle** (from the squad routine, every 500 ticks of battle time, about 14 s at 36
  ticks per second): graded experiences waiting in memory are appended to `EXPERIEN.DAT`, and, in
  single player only, `WEAPEXP.DAT` is rewritten.
- **Battle end** (TACP `0xB20B0`), when new experiences were written during the battle and it is a
  single-player game (two further flags, not identified, must also be clear): if `EXPERIEN.DAT`
  holds more than 10000 records only the newest 10000 are kept (through `TACDATA/TMPEXP.DAT`), the
  model is rebuilt from all records (section 3) and `BRAIN.DAT` is written.
- The user's GOG install showed this working: `WEAPEXP.DAT` differed from the factory copy in 10
  bytes (one weapon's entries against several armour classes), and `EXPERIEN.DAT` had 7889 records,
  5 more than `EXPER0.DAT`. `BRAIN.DAT` still equalled `BRAIN0.DAT`, so that battle had not
  reached the rebuild (open question 7).

### Experience record (114 bytes)

| Offset | Size | Meaning |
|---|---|---|
| 0 | 1 | State in memory: 0 free, 1 waiting for its outcome, 2 graded (only graded records are written) |
| 2 | 4 | Net id |
| 6 | 4 | Number of inputs n |
| 10 | 4 x 25 | Input values (integers; the first n are used) |
| 110 | 4 | Outcome class (section 6) |

`EXPER0.DAT` (checked 2026-12-02): all 7884 records are graded; per net, squad nets 1..11 have
187, 66, 7, 5, 55, 89, 153, 325, 48, 45 and 511 records, unit nets 101..112 have 411, 345, 19,
888, 492, 987, 991, 272, 81, 783, 182 and 942. By class: 647, 2246, 641 in row 0 (bad, even,
good) and 396, 3589, 365 in row 1. So the factory model knows little about squad actions 3 and 4
and unit action 103 (go prone), and row 1 (squads or units of kind 2, section 3) is more than half
the data: kind 2 is a common kind of unit, not a rare one.

In memory there are 100 slots (`0x276BD4`). When all are taken, the waiting ones are given up
without a grade.

## 2. Where the AI runs

- The battle's main tick (TACP `0x116B0`) calls, in this order: the squad layer (`0x93C70`), the
  unit layer (`0x8E770`), the item layer (`0x89230`) and, in real time only, the psionic layer
  (`0x91C90`). It then always calls the danger-map update (`0x9B140`).
- "Real time only": the psionic layer is called when the game-speed value `0xE6C24` is not 0.
  Battle set-up writes 4 there when the battle runs in real time (`0xE6D66` set) and 0 in
  turn-based play (1 instead of 4 when `0x27A805` is set); the game also writes 0 for a while and
  restores it around some screens. So in turn-based play the computer never starts a psionic
  attack. The beta calls the psionic layer in both modes, and so does OpenApoc.
- In turn-based mode these run only during the turn of the side the AI controls. In a multiplayer
  game only the host runs them.
- Each layer does a small slice of work per tick and keeps its place between ticks:
  - squad layer: one decision **stage** (section 4) for one squad per tick;
  - unit layer: one unit per tick, cycling through organisations 0..27;
  - danger map: one enemy unit per tick, cycling through organisations.
  So a squad needs about 12 ticks for a full decision, and the cost of the AI does not grow with
  the number of units per tick.
- A unit takes part only if it exists, has health above 0 and is conscious (stun below health),
  and a flag at unit +0x7C is clear (open question 3: which units have it set). Units are
  grouped by their organisation (unit +0x20) and squad (unit +0x26).
- All decisions are carried out by putting **commands into the same command queue** the game uses
  for other input (TACP `0x21180` allocates an entry; byte +4 is the command, +5 the unit). The
  AI never moves units directly.

## 3. The model ("nets")

`BRAIN.DAT` is a dump of 25 net records of 22,236 bytes each; a record with id 0 is unused. Each
net belongs to one action: 23 are used (ids 1..11 for the squad actions, 101..112 for the unit
actions).

| Offset | Meaning |
|---|---|
| 0 | Net id |
| 4 | Number of inputs (at most 25) |
| 8 | Number of outcome classes seen so far (at most 6) |
| 12 | 6 class blocks of 3704 bytes |

A class block holds, for each input, 12 floats: the input's minimum, its range, and 10 histogram
bins (stored as log-likelihoods after training); then one float (the "out of range" penalty, see
below); then a 25 x 25 float matrix.

Classes: class = 3 x row + outcome. The outcome is 0 bad, 1 even, 2 good (section 6). The row
(unit byte +0x41F for squad orders, +0x41E for individual orders, set when the order is given) is
0 or 1:

- squad layer: 1 when the squad has an active member of unit kind 2, a **brainsucker** (section
  12), else 0. In `EXPER0.DAT` the squad nets have no row-1 data at all.
- unit layer: 0 when the unit holds a squad order that targets its nearest enemy group (its squad's
  experience slot is in the target list of a unit of that group that its organisation currently
  sees) and the unit is not a brainsucker; otherwise 1. So row 0 is "acting within the squad's
  engagement" and row 1 "acting on its own".

Six classes per net is exactly 2 rows x 3 outcomes.

### Scoring a situation (TACP `0x9F330`)

For each class block of the net:

1. For each input i, find its bin: `(x_i - min_i) / range_i x 10`, truncated toward zero (the
   rounding helper `0xC32F6` sets the FPU to chop). A bin from 0 to 9 gives that bin's stored value;
   below 0 gives minus the block's penalty value, 10 or more gives plus the penalty value.
2. Combine the n values v with the block's matrix M: `q = sum over i, j of v_i x M_ij x v_j`.
3. The class weight is `exp(-0.5 x q)`.

The stored bin values are normal scores and the matrix is an inverted correlation matrix, so this
is a Gaussian copula classifier without the marginal densities. The weights are divided by their
sum, giving a probability per class. An action's **value** is
the expected outcome within the row of the order kind the action creates:
`value = (0 x P0 + 1 x P1 + 2 x P2) / (P0 + P1 + P2)`, between 0 and 2.

### Rebuilding the model (TACP `0x9FA40`)

From all records in `EXPERIEN.DAT`, for each net and class:

0. Nets are created in order of first appearance in the file. A net's class count is the highest
   class seen + 1. Minimums start at 1e10 and ranges at -2e10. All arithmetic is in 32-bit floats.
1. Ranges: for classes with fewer than 100 records every record is used; with 100 or more,
   k = count / 100 and the i-th record of the class is used when i < 100 x k and i % k == 0. The
   minimum becomes min(x - 0.5) and the maximum max(x + 0.5) over the used records; range = max -
   min.
2. Histograms: each record adds its weight to the bin of each of its inputs (bin as in scoring,
   clamped to 0..9). The weight of a record is `exp(-0.0004 x age)`, where age = N - 1 - index (the
   number of records after it), so recent experiences count most (half weight after about 1700
   newer records). The class's total weight is kept.
3. Each input's bins become normal scores: walking the bins with a running sum `cum` of the
   weights before bin j, bin j becomes `probit((w_j / 2 + cum) / total)`. Bins below the first
   non-empty bin take its value, bins above the last non-empty bin take its value. The class
   penalty is `-probit(1 / (2 x min(count, 100)))`.
   `probit` (`0xA06D0`) is Newton's method on the Numerical Recipes `erfcc` Chebyshev fit, starting
   at 0 and stopping when a step is at most 0.01; arguments outside 1e-6..0.999999 are returned
   unchanged (those bins are always overwritten by the end-bin rule).
4. The matrix starts as the identity; each record adds `exp(-0.0008 x age) x v_i x v_j` for
   i != j (v = the record's bin values as in scoring, penalties included); off-diagonal entries
   are then divided by the class's total weight (from step 2) and the matrix is inverted in place
   (`0xA0850`, Gauss-Jordan on the 25 x 25 matrix).

`BRAIN0.DAT` is **not** the rebuild of `EXPER0.DAT`: it has squad classes 3..5 that `EXPER0.DAT`
has no records for, and its per-class counts (visible through the penalties) differ. The structure
matches the algorithm exactly (all 2648 histograms are monotone, empty end bins form flat runs,
matrix diagonals are about 1), so `BRAIN0.DAT` was built by the same code from a different
experience file. In practice the factory model is used until the first rebuild, after which only
the experience file matters. The rebuild is reproduced by
[`brain_rebuild.py`](reverse-engineering/tools/brain_rebuild.py).

### Nets in `BRAIN0.DAT`

| Net id | Inputs | Classes | Used by |
|---|---|---|---|
| 1 | 9 | 5 | Squad action 1 |
| 2..7 | 17 each | 3..6 | Squad actions 2..7 |
| 8 | 12 | 6 | Squad action 8 |
| 9, 10 | 16 | 5, 6 | Squad actions 9, 10 |
| 11 | 9 | 5 | Squad action 11 |
| 101..112 | 25 each | 6 | Unit actions 101..112 |

Input ranges in `BRAIN0.DAT` go from 1 (an input that never varied for that class) to about
1.8 x 10^9 in nets 3, 5, 6, 7, 101, 102, 105, 107 and 110: the enemy-group spread inputs (section
13) square an uncertainty radius that grows without bound for long-unseen enemies, and overflow.

## 4. Squad layer (TACP `0x93C70`)

### The cycle

The routine walks organisations 0..27 and, within each, its squads (the list is rebuilt for each
organisation by `0x9BE50`, see "Squads"). For the current squad it runs one stage per tick,
following a stage list:

- normal battles: actions 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, then the final stage;
- when two scenario values (`scenario.dat` +0x38 and +0x60) are both 1: actions 1..7, 11, final
  (no 8, 9, 10). +0x38 = 1 is a battle in a building and +0x60 the building's owner organisation,
  1 = Aliens: so these are the battles in alien buildings (the Alien Dimension). The pre-release
  beta has no short list.

Actions 2..7 and 9..10 are evaluated once per **enemy group** (see section 7); those stages take
one tick per group.

For each candidate the stage computes its value V (section 3), then:

- keeps the best candidate seen so far (action, target, value);
- runs a running weighted draw: `total += V`, and the candidate replaces the current draw with
  probability `V / total` (by `random(999)` against `V x 1000 / total`). At the end each candidate
  has been drawn with probability proportional to its value.

### The final stage

1. **Give-up check** (`0x9A4D0`, skipped in the battles of the short stage list, and when any
   member's squad order is 99): with V the best value found,
   `e = (2 - V) / 150 x speed x 0.5` (speed = the game-speed setting `0xE6C24`) and
   `base = (conscious units of the organisation / its units) x (mean health / mean max health) x
   mean morale / 100` over the squad's active members, the chance is `p = 1 - base^e` (0 when
   e <= 0). When `round(1000 p)` beats a random draw the squad's running orders are ended (and
   graded), nothing new is chosen this cycle, and the squad is sent back to its centre with
   cautious settings (`0x9A890`; it first issues command 0x29 with up to six members, whose effect
   is open). So healthy, confident squads with good options
   rarely give up; battered ones with only poor options often do.
2. Otherwise `random(999) < 800` (an 80% chance) takes the best candidate; else the weighted draw.
3. **Keep or replace** (`0x953B0`): a squad with no running order always takes the new one. One with
   a running order changes only if that order's value was 0 and the new one is positive, or if
   new value / running value > 1.5.
4. The chosen action is carried out (below).

### Actions

| Action | Net | Target | What it does |
|---|---|---|---|
| 1 | 1 | An area | **Explore.** Among the line-of-sight blocks within 50 tiles horizontally and 2 levels vertically of the squad's centre, picks those its side has visited least (a per-side visit counter per block, raised by one per unit per decision cycle), tries up to 20 of them at random until one has a route, and moves the squad there (cautious, walk, spread move) |
| 2..7 | 2..7 | An enemy group | **Move on an enemy group.** Two settings x three movement kinds: actions 2, 4, 6 are cautious (behaviour cautious, walk, snap shots) and judge the route with the danger-weighted search; 3, 5, 7 are aggressive (aggressive, run, auto shots) with the plain shortest route. Actions 2 and 3 use the formation move (command 0x18), 4 and 5 the routed move (0x19, the squad follows the line-of-sight route), 6 and 7 the spread move (0x1A, members fan out on rings around the target). The squad's experience slot is added to the target list of every enemy in the group |
| 8 | 8 | An area | **Withdraw to safety.** Picks at random among the blocks with the lowest danger for its side (up to 21 tries until one is reachable) and moves there (cautious, run, formation move) |
| 9, 10 | 9, 10 | An enemy group | **Intercept.** Simulates the enemies' possible movement from where they were last seen and the squad's own movement over the block graph, and sends each member to the block where it gets ahead of the most enemy paths. Action 9 is the cautious variant, 10 the aggressive one |
| 11 | 11 | The squad's area | **Regroup and hold.** Routes the squad to its centre block if its slowest member is not there, then waits: the deadline is the travel time + 250 ticks + an exponential wait with mean 250 ticks |

The settings are given by one helper (`0x9C600`): behaviour b, movement b and fire mode 3 - b (so
cautious goes with walk and snap shots, aggressive with run and auto shots), sent only to members
not under individual control (section 5); then the group move. A group move also takes every
member out of individual control.

When an action is carried out, every squad member gets:

- the order (target block, net id, experience slot),
- the order's value (unit +0x424) and whether it was the best (80% branch) or drawn (unit +0x429),
- a deadline: now + the longest time any member needs to reach the target (estimated from its
  speed) + 250 ticks (about 7 s).

### Squads

- Before each organisation's turn in the cycle (`0x9BE50`), units that are alone in their squad
  (and not under individual control, see section 5) join the nearest squad that has fewer than
  6 members. So **squads have at most 6 units** and lone units merge into them.
- Each unit also carries a second squad number (unit +0x412). The decision is evaluated with the
  two swapped (`0x94EB0`), and when a decision is carried out units whose two numbers differ get
  a "change squad" command (0x10, `0x94F30`). How the second number is chosen is open
  question 9.

## 5. Unit layer (TACP `0x8E770`)

Runs for units with the "individual control" byte (unit +0x46C) set and not already in a later
order state (unit +0x475 <= 2). One unit per tick. A unit is put under individual control when it
is hit (damage routine `0x5F240`) or when it sees an enemy (sighting routine `0x727A0`), through
`0x91380`; a squad group move takes it out again (command 0x1B). So squads move together until
contact, and from then on each unit in contact manages its own stance, settings and short moves.

1. Outcomes of finished individual orders are graded first (`0x90C50`, section 6).
2. The unit's nearest enemy group is found. If no enemy group is known to its organisation, the
   unit only gets a "stand by" (`0x91410`).
3. Brainsuckers, hyperworms and poppers (unit kinds 2, 4, 9) do not use the model: when idle
   they run a fixed routine (`0x8F3F0`): pick the nearest unit of the nearest enemy group (by its
   true position if currently seen, else where it was last seen; a brainsucker only picks units
   without a brainsucker on them, a hyperworm skips units with byte +0x2BD set), set aggressive and
   run, and move onto it. The deadline is the travel time.
4. Otherwise the 25 inputs are computed (`0x91470`, section 13), and each of the 12 actions is
   scored with its net.
5. Selection as for squads: 80% best, 20% weighted draw. For civilians (organisation 27), or when
   all values are 0, the default is action 112.
6. A running individual order is replaced only if new value / running value > 1.25 (or the running
   value was 0 and the new one positive).

| Action | Command | Effect |
|---|---|---|
| 101 | 3 (0) | Movement: crawl |
| 102 | 3 (1) | Movement: walk |
| 103 | 3 (2) | Movement: run |
| 104 | 4 | Behaviour one step more aggressive (safe, cautious, aggressive), capped |
| 105 | 4 | Behaviour one step safer |
| 106 | 13 | Kneel (when standing) |
| 107 | 13 | Stand up (when kneeling) |
| 108 | 22 | Fire mode cycled one way (no shot, auto, snap, aimed) |
| 109 | 22 | Fire mode cycled the other way |
| 110 | 1 | **Move into range**: to a free tile with line of sight to the nearest visible enemy of the group, at a distance its weapons can use (500 / aiming error, or the throwing range, at most 15 rings) (`0x8FB80`) |
| 111 | 1, then 3 (2) | **Step out of sight**: into a neighbouring block on the far side from the enemy group, at a random free tile the group cannot see (`0x8F7F0`), running |
| 112 | 1 | Move back to the unit's start position (unit +0xD8..+0xDC) |

The deadline of an individual order is now + travel time (from `0x90990`); a squad order the unit
also holds has its deadline pushed back by the same amount.

The settings are the agent panel's buttons, identified from the tooltips the panel routine
(`0xA7490`) draws for each value:

| Field | Values | Default |
|---|---|---|
| +0x222 behaviour | 0 safe, 1 cautious, 2 aggressive | 1 |
| +0x224 movement | 0 crawl, 1 walk, 2 run | 1 |
| +0x226 fire mode | 0 no shot, 1 auto, 2 snap, 3 aimed (auto doubles the aiming error, aimed halves it) | 2 |
| +0x22A kneel | 0 standing, 1 kneeling | 0 |

## 6. Grading outcomes

Each order has an experience slot (0..99) and two tallies for it (`0xEA0EC`, `0xEA1B4`):

- **Damage taken**: when a unit is hit, the damage is added to the "taken" tally of each order the
  victim holds (`0x95880`, called from the damage routines; consecutive hits of one burst are added
  up first).
- **Damage dealt**: the same damage is added to the "dealt" tally of each order the attacker holds.
  Stunning or killing a unit (`0x6C090`) also adds the victim's health to the "dealt" tally of the
  attacker's squad order.

When an order's deadline passes (squads `0x95080`, units `0x90C50`), its outcome is:

- if nothing was taken: 1 (even) when nothing was dealt either, 2 (good) when something was;
- otherwise r = dealt / taken: r <= 0.58 is 0 (bad), r <= 1.71 is 1 (even), above is 2 (good).

(For individual orders in row 1 the measure is a travel-time difference (`0x90FA0`) compared with
-20 and +20 instead.) Unit orders are graded only 1 time in about 10 (`random(999) < 100`)
when nothing was dealt or taken; otherwise the experience is dropped, which keeps "nothing
happened" from flooding the data. Units of type 2, 4 and 9 are never graded.

The graded record goes to the experience buffer and from there into `EXPERIEN.DAT` (section 1).
So the AI learns which actions, in which situations, tend to end with it dealing more damage than
it takes.

## 7. What the AI knows

### Enemy memory

Per unit, for each organisation (all at fixed offsets per organisation inside the unit record):
the time the organisation last saw the unit (+0x2C2, -1 never), the block where it was seen
(+0x332), a movement-rate figure used for uncertainty (+0x386, at least 3), and the weapon or ammo
it was seen holding in each hand (+0x3BE, +0x3DA), and the damage it had when seen (+0x3F6: max
health - health). A unit counts as "known alive" to an organisation while max health > that
remembered damage.

- **Sighting** (`0x727A0`): every unit an organisation sees gets time, block, movement figure (its
  current movement value), weapons and damage written, and a "currently seen" countdown of 36
  ticks.
- **Dead bodies** (`0x72AE0`) seen within 1200 units with line of sight set the remembered damage
  to max health: known dead.
- **Noise**: a shot (`0x9E960`), movement (`0x9EC00`) and a projectile's origin (`0x9EE90`) are
  heard by units of other organisations within 10 tiles that do not currently see the unit and are
  in the same or a neighbouring block. Their organisation records time and block, assumes full
  health and records the weapon where it is known; idle listeners turn towards the noise.

### Enemy groups (TACP `0x9CAC0`)

For an organisation: every unit it has seen and is hostile to (relation table at `0x1D3428`
against a threshold; for civilians every non-civilian unit counts) is placed at the block where it
was last seen, with an uncertainty that grows with the time since: radius ~ (movement figure x
elapsed time / 10) / 8. Close entries are merged pairwise (closest first, same level or
connected), averaging positions, until the closest pair is farther apart than their combined
uncertainty. Each remaining cluster is one **enemy group**; every enemy unit records which group
it belongs to.

Details: entries are the known-alive hostile units with a last-seen time; r = ((movement x
(now - last seen)) / 10 / 4) / 2. The closest pair (by d = distance^2 + (r_i^2 + r_j^2) / 2) is
merged while d <= 100, if both are on the same level or connected; the merged entry is at the
average position with r^2 = d. Afterwards every enemy is assigned to the nearest cluster by its
**true** position, and clusters are numbered by first appearance. There are four independent
cluster sets (unit byte +0x414 + set): 0 for the unit layer, 1 for the squad actions 2..7 and
9..10 (recomputed at the first candidate of each pass), 2 for `0x96940`, 3 for the item layer.

### Danger map (TACP `0x9B140`)

Each line-of-sight block holds a danger value per side (block +0x62 + 2 x side; built in a second
buffer at +0x72 and swapped in when a full pass ends). For each remembered enemy it adds to every
block the enemy could have reached since it was last seen (a flood over the block graph, radius
growing with elapsed time; the memory is dropped after 250 cost units) an amount proportional to
how effective that enemy's remembered weapons have been against this side's units (from the
weapon tables; 50 when nothing is known) divided by the number of blocks covered.

Details: one unit per tick for the current organisation; after 60 units the accumulator is copied
to the live map. For a remembered enemy R = max(3, movement) x (now - last seen) / 10; at R >= 250
the memory is forgotten (last seen = -1). The flood starts from the enemy's **true** current block
over link costs up to R; the value is 16 x the mean first-table entry of its remembered weapons
against the armour of the organisation's living units. Own units count with R = 0 and a negative
value (minus the mean second-table entry of their two weapons), so areas the side holds are
safer. Each flooded block, and the blocks within 16 tiles of it that pass a visibility check
(`0x9B9E0`), get value / blocks.

### Weapon effectiveness (`WEAPEXP.DAT`)

Two tables of 44 x 26 x 15 bytes, index `weapon x 390 + armour class x 15 + target class`:

- weapon: the weapon or ammo type that hit;
- armour class (`0x9BD70`): for humanoids the armour item worn on the body part (1..15, 0 none);
  for other bodies 16..20 or 21..25 from the armour value / 10;
- target class: victim unit +0x22 (probably its damage modifier type).

On each hit the entry becomes `(9 x old + 4 x (60 x damage / weapon's nominal damage)) / 10`,
clamped to 0..255. A weapon that always does its nominal damage settles at 240. The first table
is updated from the attacker's point of view, the second from the victim's (they differ because
only the side whose turn it is updates in turn-based play). The tables feed the danger map, the
model inputs and the item layer.

## 8. Item and psionic layers

### Who takes part

- Units whose kind can use items: anthropods, skeletoids, humans and androids (unit +0x2B8, set
  at unit creation by kind; eggs, brainsuckers, multiworms, hyperworms, chrysalises, spitters,
  poppers, megaspawns, psimorphs, queenspawns and micronoids are left out).
- The usual AI conditions: alive, conscious, normal morale (+0x7C is the morale state, see below),
  controlled by the side the AI plays.

### Item layer (TACP `0x89230`)

It runs per organisation, one unit at a time, checking up to 100 items per tick. For the unit, it
values every item it could do something with. Each item keeps the unit that values it most (ties
broken at random). Once every unit of the organisation has been through, each unit takes the
item with its highest value among those it won, and the units then act in random order
(`0x8D130`). The layer then moves to the next organisation.

So it covers far more than attacks: weapon choice and reloading, grenades and launchers, gadgets,
picking items up, and **choosing which enemy to attack**. An enemy's item can only be had by
shooting the enemy who holds it. An AI unit's ordinary gunfire is otherwise the game's automatic
fire at visible enemies, using the fire mode the unit layer sets (section 5).

**Items considered** (item table `0xEA2BE`, 750 x 0x30 bytes):

| Item | Condition | Base value |
|---|---|---|
| Carried by the unit | always | 1000 |
| On the ground | seen by the organisation | 256000 / d² |
| Carried by an unconscious unit | the carrier is seen (or is of the organisation) | 256000 / d² |
| In the hand of an enemy | hostile, last seen at some time, item in a hand slot | see below |
| Carried by a conscious unit of the organisation | not at the unit's own tile (passing items between squad members) | 256000 / d², or 1000 for a gun or clip of a member in line of sight |

- d = 16 + 2 x the largest + the middle + the smallest of |dx|, |dy|, |dz| in tiles (`0x49B00`).
- An enemy's item: (256000 / d / d) x 20 / (now - last seen + 20) x (n + 1) / (S + n + 1). Here n
  is the unit's body part count (5 for humanoids, 6 for some other bodies) and S is the sum, over
  the unit's own body parts, of the attacker-side weapon table entries (`0x1CAE18`) for the two
  weapons last seen in the enemy's hands, against the unit's own armour and target class. So the AI goes after
  near, recently seen enemies whose weapons do little to it.
- A unit under individual control (section 5) halves the value of an item it would have to walk
  to.
- Items the unit does not carry are worth less when they do not fit or slow it down. Free space
  F = 38 - the space in use, item size Z = width x height: the value is multiplied by
  (F² - Z²) / (F² + Z²) and is 0 when Z > F. The value is also scaled by new speed / old speed
  when the item's weight would change the unit's speed.

**By item class** (item types `0x2B2852`, the equipment table; weapons `0x2B2612`, general items
`0x2B2E70`, payloads `0x2B1EF4`):

- **Quality factor** of a payload p (ammo, grenade or built-in): f = max(0, 20 x (mean of the
  victim-side weapon table row of p over all 390 armour and target classes) - 950); the value
  is multiplied by f / 50. A row averaging 50 (the factory default) gives 1; 47.5 or less gives
  0.
- **Gun, loaded** (weapon with a clip or built-in ammo): for each of its up to three ammo kinds
  p:
  - range: with no current target (unit +0x258), the value is multiplied by range / 120 when the
    range is under 120. With a target at distance D (x and y x 24, z x 40), it is multiplied by
    range / D when D exceeds the range, then by 2 / (D x aiming error / 24000 + 1) (`0x63C90`,
    computed as if p were loaded);
  - ammo: with r the rounds of p in the unit's clips, R the rounds of a full clip and L the rounds
    loaded, a carried gun is worth (2L + r + R) / (r + R) more when p is the loaded ammo; a gun not
    carried, (2r + 1) / (r + 1) (+1). If no other gun of the unit uses p, the value is multiplied
    by (4r' + 5R) / (r' + 2R), with r' = r + 2L when p is loaded;
  - explosive p (depletion rate > 0): the value is changed by the best target t for p (below):
    x (3t + 1000) / (t + 1000) when t >= 0, x 1000 / (1000 - t) when t < 0, -1 when there is none;
  - x quality factor of p.
  The gun's value is the best kind's. Its clip to load is that kind's fullest clip, unless that
  is the ammo already loaded and the clip holds no more rounds than the gun.
- **Gun, empty**: 0.
- **Grenade** (weapon with a built-in payload and nothing loaded): 0 if already primed. With n
  other grenades of the same payload carried, x (n + 1) / (n + 2) when carried, / (n + 2)
  otherwise. Then the best target t: when found and t > 0, x 24t / (t + 1000), and the unit will
  throw; otherwise x 128P / (P + 2000), P = damage³ / depletion² (the grenade's raw power).
  Then x quality factor.
- **Clip** (general item with a payload): only if one of the unit's guns takes it. With r rounds
  of that ammo already carried and k the clip's rounds: carried, x 15r / (r - k + 1) (+1);
  otherwise x 15 (k + r) / (r + 1). Explosive ammo: the best target changes the value as for
  guns. Then x quality factor.
- **Gadgets** (general items by type):

| Type | Value | Use |
|---|---|---|
| 1 Motion scanner, 12 Medikit | x 16, only for a player-controlled organisation's unit picking one up when it has none | (not used by the computer) |
| 5 Mind shield, 8 Disruptor shield | x 12; not picked up when one is carried | held in a hand |
| 10 Cloaking field | x 12; not picked up when one is carried | held and switched on |
| 6 Mind bender | x 24, then x V / (V + 500) with V the psionic layer's best option (below); 0 without an option when one is carried | held; the psionic layer uses it |
| 9 Teleporter | when the unit can move: x 24 (Q + 100) / 200 to pick up (Q = % of the organisation's units carrying one); carried: x 24 T / (T + 200) x Q / 100, with T the walking time to its destination left after the teleporter recharges (x 2 under individual control) | held |
| other (probes, analysers, trackers, detectors, force fields) | x 16k / (k + 2), only to pick up | (loot) |

**Best target for an explosive payload** (`0x8AE20`, range = payload range / 24 tiles in each
axis). The value of a point is the blast evaluation (`0x7D910`): for every unit within 11 tiles
across and 7 up or down that the explosion reaches, minus relation x damage there (relation +100
allies, -100 enemies, -45 in between, 0 neutral; table `0x1D3428`, using the controlling
organisation of a mind-controlled unit). Gas and fire count only on units they can harm (the
damage modifier of the unit and its armour, `0x49EC0`); explosive and psionic blast always count.
Candidates, depending on the payload:

| Payload | Target | Value |
|---|---|---|
| Smoke | between the unit and the nearest seen enemy in line of sight, one blast radius from the unit, when the unit moves away from it or its squad withdraws (action 8) | blast + 10000 |
| Gas, fire, stun gas | the unit's current target; the nearest enemy group centre in line of sight | blast |
| Explosive, timed or impact | as above, plus: the centres of up to four blocks linked to the unit's block that are in line of sight | blast + 4 x block priority for the side |
| | the opening into the farthest block on the unit's route it can reach in a straight line (only while moving on an order) | blast + n x 300 x (2b + 1000) / (b + 1000), n = blocks skipped |
| | the most powerful explosive item lying in sight that its organisation did not drop (to set it off) | blast + its power |
| Explosive, proximity | on the path of the nearest seen enemy the unit is moving away from | blast + 20000 / (path / 2 + 1) |
| | a random point in the unit's target block | blast, or 50000 when that is 0 |
| Explosive, boomeroid | the unit's current target; the open block below with the highest priority for the side | blast + 4 x priority |

**Acting on the chosen item** (`0x8D130`, `0x8DDA0`):

- Carried, not in a hand: moved into a hand (command 8); when both hands are full, the hand item
  goes where the new one was. A gun's clip is loaded (command 8 to the gun).
- Carried in the second hand while the first is free or holds less: hands swapped (command 7).
- In a hand: a launcher with explosive ammo fires at its best target point (commands 0x11, 0xC);
  a grenade is primed (with a fuse long enough to reach the point) and thrown at it (command 0x14),
  when the throw is possible (`0x7E3C0`, `0x803A0`); a cloaking field is switched on (command
  0x11). After throwing at an opening on its route the unit resumes its move (order state 1).
- A carried clip (it often wins: with r = k, its value is 15k times the base): command 8 moves it
  into the right hand, which in the game's inventory loads it into the gun held there. What
  happens with a gun that is already full, and with a clip whose gun is not in that hand, is not
  analysed (open question 5).
- On the ground or on an unconscious unit: walk to it (command 1, order state 3) and pick it up
  when within 1 tile on the same level (command 8). The unit's previous move and settings are
  restored afterwards (`0x8E420`).
- In an enemy's hand: attack that enemy (command 6) if it is hostile.
- Carried by a squad member: walk to it and take it (commands 1 and 0x14).
- A unit already busy with an order state above 3, or carrying out a command it cannot interrupt
  (throwing, firing), is skipped.

### Psionic layer (TACP `0x91C90`, `0x91ED0`)

One unit per tick, cycling through all units. A unit that holds a mind bender in a hand switches
it on (command 0x11) and then picks its best psionic option:

- Attacks tried, in random order: **control** (cost 32), **stun** (16) and **panic** (10)
  (table `0x1C6F20`: probe 8 and the friendly links are never chosen by the AI).
- Targets: every alive, conscious unit with normal morale that is hostile and currently seen by
  the organisation.
- Base: with E the unit's psi energy (+0x75), c the attack cost and u its upkeep, value =
  (E - c) x 1000 / E x chance / 100 x (E - u) / E, where chance is the game's success chance
  (`0x87C60`: attack = psi attack x 40 / cost, chance = 100 x attack x (100 - defence) /
  (attack x (100 - defence) + 100 x defence), needing line of sight or a target within 1200 units
  and the psi path checks). The link the unit already runs scores 1000 before upkeep.
- Control: x 4 (A + B) / (A + B + 400), where A and B sum the target's weapons in the
  victim-side and attacker-side weapon tables against the target's own and the unit's armour:
  dangerous, well-armed enemies are worth controlling.
- Stun: x 2S / (S + 200), S = the target's weapons against the unit (attacker-side table).
- Panic: x 100 / (S + 200): weakly armed enemies are panicked.
- When the best option differs from the link the unit runs, the old link is ended and the new
  attack started (command 0x15).

### Morale state (unit +0x7C)

+0x7C is the morale state that keeps a unit out of every AI layer. These are the game's morale
routines, not the AI's; the settings from before are saved on entering a state and restored by
`0xB1C70` (state 0, normal).

- 2, panic (`0xB1860`): takes up to 10 enemies the organisation sees, then steps from the unit's
  block to the linked block with the largest sum of distances from those enemies, and on from
  there while that keeps improving; the unit runs to the last block reached.
- 3, berserk (`0xB16A0`): behaviour aggressive, fire mode auto; with no current target the unit
  runs to a random tile up to 10 tiles away across and 1 level up or down.
- 4, frozen (`0xB15B0`): behaviour safe, no fire; the unit stays.
- 1 (`0xB1B70`): not analysed.

## 9. Civilians

Civilians (organisation 27) go through both layers like everyone else, with these differences:

- every non-civilian unit counts as a threat to them;
- squad actions 2..7, 9 and 10 return no candidate for them, so they choose between exploring (1),
  withdrawing to the safest area (8) and the squad-wide action (11);
- in the unit layer their default is "go back to the start position" (112);
- they route around the danger map like any squad.

This is why civilians in the original drift around and get out of the way, rather than walking
into fights.

## 10. How this shows in the game

- Aliens and humans act as **squads of up to 6** that move together; lone survivors join others.
- A squad's choice depends on the situation the model sees, so the same squad will sometimes
  advance, sometimes hold or withdraw. About one decision in five is a weighted random pick, which
  keeps it unpredictable.
- Orders stick: a squad moving on you keeps going until its deadline (travel time + about 7 s) or
  until something clearly better (1.5x) turns up.
- Squads **remember** where they last saw your agents and how well armed they were. They avoid
  routes through areas you hold with weapons that have hurt them, and they search where you might
  have gone, not where you are.
- The AI **adapts to your campaign**: weapons that keep hurting a given armour become more feared,
  and actions that went badly become less attractive after the next battle's rebuild. Starting a
  new game resets it to the factory state (in the release; the beta and OpenApoc keep it).
- The per-unit layer constantly adjusts stance, speed and behaviour settings, and makes short moves
  to cover or back to safety.

## 11. Comparison with OpenApoc

`BattleAIOriginal` and `BrainModel` implement this design; where they still differ is listed at
the end of this section. Before them, OpenApoc (`game/state/battle/ai/`) shared nothing with this
design:

- **No model, no learning.** OpenApoc never reads `BRAIN0.DAT`, `EXPER0.DAT` or `WEAPEXP0.DAT` and
  keeps no AI state in saves.
- **Hand-written scores.** `UnitAIVanilla` picks the attack with the highest
  `chance to hit x damage / time` from its own approximations (damage x 1.5 against the target's
  leg armour, a made-up hit chance, grenades assumed to hit 80%, psi attacks scaled by 64/16/8).
  None of these figures has a source in the original.
- **Group AI by unit type.** The extractor (`extract_agent_types.cpp`) hard-codes each unit type as
  Civilian, Loner or Group. The original has no such table: everyone is in squads, and individual
  control is a per-unit flag (open question 3 for where it comes from).
- **Squads:** `TacticalAIVanilla` sends up to 3 groups per think to the centre of a random
  reachable block, with nearby squad members; no exploration memory, no danger, no targets.
- **Knowledge:** OpenApoc's AI uses the live `visibleEnemies` sets; it has no memory of last-seen
  positions, no uncertainty and no danger map.
- **Civilians** get no decisions from `UnitAIVanilla` and only random patrols (50% walking, 50%
  running) from the tactical AI. They do not avoid danger.
- **Order persistence:** OpenApoc re-thinks on fixed timers and events; the original keeps orders
  until a deadline or a 1.5x (1.25x) better option.

Bugs found in OpenApoc's AI while comparing (moot once replaced, but they explain what players
see now):

- `TacticalAIVanilla::think`: the retreat roll compares `random(100)` with an integer division
  that is always 0 or negative, so AI sides **never retreat**.
- `UnitAIHelper::getFallbackMovement`: the roll is inverted (it falls back with 100 - chance), and
  the "closer than 6 tiles" term uses `min(0, 6 - distance)`, so being close lowers the chance
  instead of raising it.
- `UnitAIHelper::getRetreatMovement`: inverted too; the chance equals morale, so the bravest units
  retreat most (only reached with `forced`, so latent).
- `UnitAIHelper::getTakeCoverMovement`: not implemented; it makes the unit go prone and logs
  "Implement take cover" every time.
- `UnitAIVanilla::routine`: meant to put the longest-range weapon in the right hand, but never
  stores the weapon it finds, so it never swaps.
- `UnitAIBehavior` and `UnitAIHardcore` are empty.

### Where the implementation still differs

- **Item and psionic layers** (section 8) are implemented in `BattleAIOriginal::itemStep`
  and `psiStep`; OpenApoc's attack AI is reduced to the brainsucker's and popper's own attacks,
  and its weapon and gadget handling in `UnitAIVanilla::routine` is removed. AI sides fire
  automatically on their own turn-based turn too (`UnitAIDefault`), as the original's units do.
  Differences:
  - The pass values one unit per tick (not up to 100 items per tick); the speed factor (new speed
    / old speed for the item's weight) is left out; the space in use counts the equipment
    screen size of everything carried but armour, against the original's 38.
  - Which kinds use items is a list of OpenApoc agent types (section 8, "Who takes part").
  - Units whose agent type has no inventory (civilians; OpenApoc gives them no equipment
    slots) never use items. The original counts every human, civilians included; whether its
    civilians pick items up was not checked. Before this (fixed 2026-12-03) a civilian in the
    first mission walked to an item and failed to put it in a hand, which raised an error dialog.
  - Payload classes come from the damage type: smoke (smoke effect), gas (gas or fire block type),
    explosive (physical with a depletion rate); the quality factor uses OpenApoc's damage-type
    weapon table (see "Weapon tables" below).
  - Blast evaluation: the damage at a unit is damage - depletion x the largest axis distance in
    tiles (the original simulates the explosion, `0x7BCA0`, open); gas and fire skip a unit whose
    damage modifier gives 0 or less for it (armour is not looked at); enemies count only while
    the organisation sees them.
  - Best targets left out: the opening on the unit's route, the proximity mine on an enemy's
    path, and the boomeroid's open block below. Smoke is aimed one blast radius from the unit
    towards the nearest seen enemy; a proximity charge at a random tile of the block of the
    unit's order target.
  - Aiming error is 100 - OpenApoc's accuracy (as for the unit layer). Up to three ammo kinds are
    taken in the order of the weapon's ammo list.
  - A carried clip, when chosen, is loaded into a gun in hand that takes it and holds fewer
    rounds, else nothing happens (open question 5). So a unit with a spare clip rarely throws
    grenades.
  - `UnitAIVanilla::routine` still reloads every gun that needs it and sets the turn-based
    reserve settings, as OpenApoc did; the original reloads only through the item layer.
  - Acting: an item goes into the right hand (the left when only it is free) with OpenApoc's
    `ensureItemInSlot`; hands are not swapped separately (command 7). Grenades are primed as
    OpenApoc's AI did before (impact, or boomeroid), not with a fuse for the distance. Taking an
    item from the ground or a squad member is instant once within 1 tile on the same level (TUs
    for a pick-up in turn-based), into a free hand the item fits, else the first place it fits
    (nothing is taken when there is none); the unit then resumes its order. Primed or falling
    items on the ground are not considered. Attacking an enemy's holder uses `canAttackUnit` /
    `startAttacking`.
  - Teleporter value: the walking time is OpenApoc's travel time to the order's target, without
    the recharge time taken off.
  - Teleporting follows the pre-release beta (battle-ai-beta-comparison.md), not the release:
    `teleportStep` runs every tick in both modes; every unit may jump except a squad member
    exploring, when the charge (less 64 for a squad member) covers the distance to where it is
    walking (its goto mission's target). It lands there or on the first free tile around it, by
    OpenApoc's teleport checks; the 8 directions are OpenApoc's order (the original's table was not
    read). For everyone, the player included, a jump uses charge equal to its distance in tiles
    (the beta's rule) instead of needing and emptying a full charge; the TU cost is OpenApoc's.
  - Psionics: chance is `getPsiChanceForEquipment` (OpenApoc's formula and checks), energy is the
    agent's psi energy; the cost and upkeep figures are the original's table. As in the
    pre-release beta, the psionic layer runs in turn-based play too, on the side's own turn (the
    release runs it in real time only).
- **Fire mode changes and OpenApoc's firing delay** (open, seen in play 2026-12-02: in the first
  mission an anthropod stopped and aimed at the soldiers but never fired). The AI sets the fire
  mode through squad settings (3 - behaviour) and unit actions 108/109, which cycle through "no
  shot" (OpenApoc's cease fire). In OpenApoc a gun that is firing restarts its delay
  (`fire_delay / mode`, the full delay for aimed) whenever the unit's fire mode changes
  (`AEquipment::update`), so a unit whose mode keeps changing may never shoot; with "no shot" it
  does not shoot at all. Not confirmed which happened: the log does not record fire mode changes.
  Whether the original restarts its aim on a mode change is not analysed. The original's pause
  after an order (below) holds back only turning, not firing, so it does not explain this.
- **Pause after an order**: as in the beta, a move or attack order starts a pause of
  (behaviour + 1) x 40 ticks during which the unit does not turn on its own (`UnitAIDefault`
  turning to an attacker, or to an enemy it cannot fire at). The release adds 20 ticks. Only the
  AI's own orders start it; the original pauses the player's units too, sets it only when the unit
  is in contact, and never lets a unit under individual control make those turns at all.
- **Morale**: panic and berserk are still OpenApoc's `UnitAILowMorale`, not the original's moves
  (section 8, "Morale state"). OpenApoc's movement AI (patrols, cover, fallback, pursuit,
  retreat) is removed.
- **Per-battle AI state is not saved**: loading a battle in progress starts the AI with an empty
  memory and no running orders.
- **What the AI learns persists**, as in the pre-release beta and as the manual describes (players
  exchanging AI files): experiences and weapon tables live in `experiences.txt` and `weapons.txt`
  in the battle AI directory (option `Game.BattleAI.Directory`, default `./battleai`), are read
  when a battle starts and written when it ends. They are not in saved games, and a new game does
  not reset them (the release copies the factory files at a new game and keeps them per save).
  Without the files the factory `EXPER0.DAT` / `BRAIN0.DAT` are used. The files are OpenApoc's
  own text format, not the original's `EXPERIEN.DAT` / `WEAPEXP.DAT`.
- **Weapon tables** are keyed by damage type instead of the original's 44 weapon types (OpenApoc's
  projectiles do not carry their weapon), armour classes come from the armour value (worn armour
  1..15 by value / 10, natural armour 16..20), target classes from a hash of the damage modifier;
  they start at 50 everywhere, where the factory `WEAPEXP0.DAT` differs from 50 in 63 entries.
- **Blocks and distances**: OpenApoc's line-of-sight blocks and link costs are its own; link costs
  are halved to approximate the original's distance figure. The route's per-block weight and
  slope term are left out, and the danger weight is 100 (the original's is a scenario value that
  is not identified). Danger spreads to blocks within 16 tiles without the original's visibility
  test.
- **Moves**: the formation move is OpenApoc's group move; the routed move sends each member
  straight to the target with OpenApoc's path-finding; the spread move uses rings of 1 tile per 8
  members. "Move into range" does not check line of sight to the enemy; "step out of sight" picks
  the neighbouring block farthest from the enemy rather than a random tile hidden from it.
- **Intercept** (actions 9, 10) is a simplified version of the original's simulation: blocks the
  squad reaches before the enemies could, coverage = such blocks / blocks the enemies can reach.
- **Row 1 of unit orders** is graded by damage like row 0, not by the original's travel-time
  measure; the game-speed factor in the give-up chance is 1. The short stage list is not used, as
  in the beta (the release uses it in battles in alien-owned buildings, i.e. the Alien Dimension:
  no withdraw or intercept there); the give-up check is skipped in those battles, as in both
  builds (battle-ai-beta-comparison.md).
- **Turn-based**: each squad and unit decides once per turn; running orders are re-issued at the
  start of the side's turn.
- **Time**: the AI counts the original's ticks as 4 OpenApoc ticks (36 per second).
- **Unit figures**: speed (+0x100) is `getActualSpeedValue()`; max health and health are the
  agent's health stats; the aiming error (input 11, move into range) is 100 - the weapon's
  accuracy, not the original's `0x63C90` formula; the counters +0x286 / +0x287 are taken to be
  hits made and hits taken (this spec says "very likely"); morale for the give-up chance is the agent's
  morale stat.
- **Who takes part**: units count as active when alive, conscious, not retreated and with normal
  morale (panicking or berserk units are left to OpenApoc's low-morale AI, as +0x7C keeps them out
  of the original's AI). The AI runs for every side but the player's
  (in hotseat only for civilians), like OpenApoc's AI before it.
- **Squads**: only the squad number is used; the original's second squad number (+0x412, swapped
  evaluations, "change squad" commands) is not implemented (open question 4). Lone units
  join the nearest squad by distance to its first member, not the squad centre.
- **Enemy memory**: the movement figure is the unit's speed while it moves and 0 when it stands
  (the original copies its current movement value +0xF8). Noise is checked every 9 ticks from
  units that are moving or attacking (no separate projectile-origin noise), and idle listeners do
  not turn towards it. Bodies are known dead when the death happens on a tile the organisation
  sees, not by the original's later 1200-unit sighting check.
- **Enemy groups**: two entries may merge when their levels differ by at most 1.5, instead of the
  original's same-level-or-`0x4C5C0` test.
- **Danger map**: kept per organisation, not per side through the original's organisation-to-side
  table; one organisation's map is recomputed in full every 60 ticks instead of one unit per tick;
  a flood's share is value / blocks covered (the original's extra count divisor is not
  identified). The block graph is rebuilt every 10 seconds.
- **Unit layer**: with no enemy group known the unit does nothing (the original's "stand by",
  `0x91410`, is not analysed); the order state +0x475 is not modelled. Orders that do not move get
  a deadline of 1 second (36 ticks), an OpenApoc choice so the unit is not re-scored every tick.
- **Fixed routine**: brainsuckers skip targets that already carry one or are immune
  (`immuneToBrainsuckers`), not by the original's +0x2A / `0x6BEE0` tests; hyperworms do not skip
  units with +0x2BD set (not identified); a running squad order's deadline is not extended.
- **Action 11** always moves when the slowest member is outside the centre block (the original's
  "no move" case for long routes depends on an unidentified scenario value).
- **Grading**: knocking out or killing a unit adds its max health to the attacker's squad order
  (the original adds the victim's health at that moment). Graded experiences are kept in memory and
  written to the battle AI directory when the battle ends, instead of being appended to a file
  every 500 ticks; quitting the game during a battle loses them. The model is marked for
  rebuilding after every battle that graded anything (the original also requires single player
  and no `DEMO` switch); the rebuild itself runs at the start of the next battle.
- **Fire mode order** (no shot, auto, snap, aimed) rests on open question 9.
- **Repeatability**: with a fixed seed (`tests/test_battle_ai.cpp`) two runs of the same raid still
  differ (number of decisions, item actions, units moved). The AI's own containers are ordered by
  id, so the cause is elsewhere in the battle code (not investigated); it makes a given fight hard
  to replay exactly.

## 12. Battle unit fields used by the AI

Unit records: 60 x 0x49C bytes at TACP `0x109ED0` (same in both builds). Confidence: **high**
where the use is unambiguous, otherwise marked.

| Offset | Meaning |
|---|---|
| +0x00 | Unit kind: the agent type's battle id (UFO2P agent type +0x68): 1 egg, 2 brainsucker, 3 multiworm, 4 hyperworm, 5 chrysalis, 6 anthropod, 7 skeletoid, 8 spitter, 9 popper, 10 megaspawn, 11 psimorph, 12 queenspawn, 13 micronoid, then humans and androids (21 corporate boss); -1 empty |
| +0x20 | Organisation (0..27; 27 civilians) |
| +0x22 | Target class for the weapon tables (probably the damage modifier type) |
| +0x24 | Controlling side (must be the side whose turn it is, or real time) |
| +0x26 | Squad |
| +0x32, +0x34 | Items in the two hands (index into the item table at `0xEA2BE`, 0x30 bytes each) |
| +0x45 | Body kind for armour classes (0 humanoid with armour items, 1, 2 other) |
| +0x62 | Max health (compared with the remembered damage +0x3F6 for "known alive") |
| +0x64 | Health |
| +0x75 | Psi energy |
| +0x7C | Morale state: 0 normal, 2 panic, 3 berserk, 4 frozen (section 8); the AI skips units not at 0 |
| +0x80 | Stun damage (conscious while below health) |
| +0x100 | Speed (4..9 in the factory data; 0: cannot move; travel time `0x90990`) |
| +0xF8 | Current movement value (copied into the enemy memory as the movement figure) |
| +0x21C | Body stance (0 standing, 1 kneeling, 2 prone; aiming error x0.8 / x0.6) |
| +0x286, +0x287 | Counters averaged in the squad inputs (hits made and hits taken, very likely) |
| +0xAA, +0xAC, +0xAE | Position x, y, z |
| +0xD8..+0xDC | Start position (unit action 112) |
| +0x214, +0x216, +0x218 | Where the unit is heading, or the position of the unit it attacks (the teleporter routine jumps there) |
| +0x222, +0x224, +0x226, +0x22A | Behaviour, movement, fire mode, kneel (section 5) |
| +0x258 | Current target unit (-1 none) |
| +0x28A | Pause after a move or attack order given in contact: (behaviour + 1) x 40 + 20 ticks (beta: without the + 20); no turning on its own meanwhile ([battle-ai-beta-comparison.md](battle-ai-beta-comparison.md)) |
| +0x2B8 | Can use items (set by unit kind, section 8) |
| +0x2C0 | Current line-of-sight block |
| +0x2C2 + 4 x org | Time last seen by that organisation (-1 never) |
| +0x332 + 2 x org | Block where last seen |
| +0x386 + 2 x org | Movement figure for the uncertainty radius |
| +0x3BE + org, +0x3DA + org | Weapons seen in its hands |
| +0x412 | Second squad number (section 4) |
| +0x414 + set | Enemy group this unit belongs to, for each of the four cluster sets |
| +0x3F6 + org | Damage when last seen by that organisation |
| +0x41A, +0x41C | Individual and squad order: the action, -1 none (written through command 0x1E, `0x97024`, with the experience slot +0x432 / +0x434; the teleporter routine tests the squad action) |
| +0x41E, +0x41F | Row of each order (section 3) |
| +0x420, +0x424 | Value of each order |
| +0x428, +0x429 | Each order was the best (1) or drawn (0) |
| +0x42A, +0x42E | Deadlines |
| +0x432, +0x434 | Experience slots |
| +0x436 | Up to 20 experience slots of enemy orders that target this unit |
| +0x45E..+0x46A | Squad data copied when joining a squad |
| +0x46C | Individual control (unit layer): set when hit or on seeing an enemy, cleared by squad moves; command 0x1B sets it |
| +0x475 | Order state (1 resume a move after a throw, 2 fixed routine, 3 fetching an item) |
| +0x478 | Inventory space in use (38 free at most) |

## 13. Model inputs

All inputs are integers. "Active members" are the squad's units that exist, are alive and
conscious, belong to the side whose turn it is (or real time), and have +0x7C clear. Means are
integer means (truncated). Positions are in tiles.

Common terms:

- **Squad block** (inputs 0..6, the same in every squad net): 0 active members; 1 members that
  are brainsuckers; 2 mean max health; 3 mean health; 4 mean speed (+0x100); 5 mean of counter
  +0x286 x 10; 6 mean of counter +0x287 x 10.
- **Spread** of a set of points: mean(x^2 + y^2 + z^2) - cx^2 - cy^2 - cz^2 with c the mean point
  (integer arithmetic, every mean truncated).
- **Group** (enemy group of the target): its known-alive members; its centre is the mean of their
  remembered block centres. Group spread uses each member's remembered block centre plus the
  square of its uncertainty radius u = ((movement x (now - last seen)) / 10) / 4.
- **Our weapons vs them**: the sum over our units, their two hand weapons (the loaded ammo, or the
  weapon's default) and over the enemies' armour parts, of the second weapon table at (weapon,
  armour class of the part, enemy target class), divided by (our units x enemies).
- **Their weapons vs us**: the same with the enemies' remembered weapons against our armour, first
  table.
- **Danger** of a block: the danger map value for the organisation's side.

| Net | Inputs |
|---|---|
| 1 (explore), 9 | squad block; 7 spread; 8 mean danger x 10 over the blocks within 50 tiles (x, y) and 2 levels of the squad centre |
| 2..7 (move on group), 17 | squad block; 7 spread; 8 our weapons vs them; 9 enemies in the group; 10 their mean remembered damage; 11 their mean movement figure; 12 group spread; 13 their weapons vs us; 14 the lowest round(100 x order value) among the organisation's other squads already targeting the group (100 if none); 15 route length (sum of link costs; 0 if already there); 16 route danger (sum of link cost x (danger of both blocks)) for actions 2..5, the map's mean danger for 6 and 7 |
| 8 (withdraw), 12 | squad block; 7 spread; 8 danger at the squad's block; 9 danger at the target block; 10 route length; 11 route danger |
| 9, 10 (intercept), 16 | inputs 0..14 as nets 2..7; 15 round(100 x coverage) from the intercept simulation |
| 11 (regroup), 9 | 0 members; 1 brainsuckers; 2 mean max health; 3 mean health; 4 mean +0x286 x 10; 5 mean +0x287 x 10; 6 mean danger at the members' blocks; 7 spread; 8 danger at the squad's block |
| 101..112 (unit), 25 | 0..2 one-hot movement setting (crawl, walk, run); 3 behaviour; 4 kneel; 5 fire mode as 4 - mode (aimed 1, snap 2, auto 3; no shot 0); 6 max health; 7 health; 8 speed; 9 counter +0x286; 10 its weapons vs the group / enemies; 11 its best aiming error over loaded hands (1000 if none); 12..16 squad members, mean max health, mean health, mean speed, mean +0x286 x 10; 17 squad spread; 18 squad weapons vs the group; 19 enemies in the group; 20 their mean remembered damage; 21 their mean movement figure; 22 group spread; 23 their weapons vs the squad; 24 distance squad centre to group centre as 2 x max + mid + min of the absolute differences |

Routes (`0x9D250` danger-weighted, `0x4A1E0` plain): a bucket Dijkstra over line-of-sight blocks
with a cost cap of 250. Entering block n from block c costs `(w_n + 1) x (4 x (h_n - h_c) / K1 +
link) / 4` (w a per-block weight, h the block's distance figure, K1 a scenario constant); the
danger-weighted search multiplies it by `max(0, danger_c) / K2 + 1`. A route that does not reach
the target makes the candidate invalid; route outputs are at most 25 blocks.

Inputs that cannot be computed (no members, no group, no route) make the candidate invalid: it is
not scored and cannot be chosen.

## Addresses

TACP, GOG build, with the v1.0 twin found by `compare_semantics.py`.

| GOG | v1.0 | What |
|---|---|---|
| `0x116B0` | `0x11620` | Battle main tick |
| `0x14AF0` | `0x14948` | Battle start: weapon tables, model load or rebuild |
| `0xB20B0` | `0xB3B28` | Battle end: experience trim, model rebuild, `BRAIN.DAT` write |
| `0x93C70` | `0x95490` | Squad layer |
| `0x8E770` | `0x8FD58` | Unit layer |
| `0x89230` | `0x8A524` | Item layer |
| `0x91C90` | `0x9341C` | Psionic layer |
| `0x9B140` | `0x9CC14` | Danger map |
| `0x9CAC0` | `0x9E5BC` | Enemy groups |
| `0x9D250` | `0x9ED80` | Route over line-of-sight blocks, danger-weighted |
| `0x9F330` | `0xA0FB0` | Score a situation with a net |
| `0x9F4F0` | `0xA1148` | Start an experience (state 1) |
| `0x9F5F0` | `0xA124C` | Grade an experience (state 2) |
| `0x9F680` | `0xA12A4` | Append graded experiences to `EXPERIEN.DAT` |
| `0x9F700` | `0xA1324` | Keep the newest 10000 experiences |
| `0x9F8A0` | | Find or create a net by id |
| `0x9FA40` | `0xA15F4` | Rebuild the model from `EXPERIEN.DAT` |
| `0x9D140` / `0x9D1D0` | | Write / read `WEAPEXP.DAT` |
| `0x95880` | `0x97108` | Damage tallies and weapon-table update on each hit |
| `0x95080` | `0x96908` | Grade squad orders |
| `0x90C50` | `0x92354` | Grade unit orders |
| `0x9A4D0` | `0x9BF90` | Squad give-up check |
| `0x953B0` | `0x96C3C` | Keep or replace a squad order |
| `0x9BE50` | | Squad list per organisation; lone units join squads; visit counter |
| `0x96BB0`, `0x96C50`, `0x96F50` | `0x98530`, `0x985D0`, `0x988E0` | Action 1: value, inputs, execute |
| `0x97370`, `0x974D0`, `0x98010` | `0x98CEC`, `0x98E4C`, `0x999E8` | Actions 2..7 |
| `0x98300`, `0x983B0`, `0x98A20` | `0x99CE0`, `0x99D88`, `0x9A424` | Action 8 |
| `0x98C00`, `0x98D70`, `0x995F0` | `0x9A60C`, `0x9A77C`, `0x9B058` | Actions 9, 10 |
| `0x99D40`, `0x99DE0`, `0x9A0B0` | `0x9B7E0`, `0x9B880`, `0x9BB5C` | Action 11 |
| `0x91470` | `0x92BAC` | Unit layer inputs |
| `0x9CAC0` | | Enemy clusters (four sets) |
| `0x727A0`, `0x72AE0` | | Sighting and dead-body memory |
| `0x9E960`, `0x9EC00`, `0x9EE90` | | Noise memory: shot, movement, projectile origin |
| `0x91380` | | Put a unit under individual control |
| `0x8F3F0` | | Fixed routine for brainsuckers, hyperworms and poppers |
| `0x8FB80`, `0x8F7F0` | | Unit move targets: into range, out of sight |
| `0x9D760` | | Intercept simulation (actions 9, 10) |
| `0x4A1E0` | | Route over line-of-sight blocks, plain |
| `0xA06D0`, `0xA0850` | | Probit, matrix inversion |
| `0xA2500`, `0xA1AE0`, `0xA1F60` | | Formation, routed and spread group moves (commands 0x18, 0x19, 0x1A) |
| `0xA7490` | | Agent panel buttons (settings tooltips) |
| `0x8AE20` | | Best target point for an explosive payload |
| `0x7D910` | | Blast evaluation at a point |
| `0x8D130`, `0x8DDA0`, `0x8E420` | | Act on the chosen item; use the item in hand; resume the previous move |
| `0x8BE80`, `0x8C110`, `0x8C480`, `0x8C690`, `0x8CC90`, `0x8CE70` | | Target points: opening on the route, smoke cover, explosive item, proximity mine on a path, mine in a block, boomeroid block |
| `0x91ED0`, `0x87C60` | | Psionic option; psionic success chance |
| `0xB15B0`, `0xB16A0`, `0xB1860`, `0xB1B70`, `0xB1C70` | | Morale states 4, 3, 2, 1, 0 |
| `0x9C600` | | Give a squad its behaviour settings (command 0x1D) and a group move (0x18 / 0x19 / 0x1A via `0xA1610` / `0xA1760` / `0xA18B0`) |

UFO2P, GOG build: `0xA61E0` new game copies, `0xA5F40` save, `0xA6040` load. Strings: TACP
`0xE0C98` `TACDATA/BRAIN.DAT`, `0xE3104` / `0xE32AC` `TACDATA/EXPERIEN.DAT`, `0xE327C`
`TACDATA/WEAPEXP.DAT`.

Constants: selection `random(999) < 800`; replace ratios 1.5 (`0xE3220`) and 1.25 (`0xE31EC`);
grade thresholds 0.58 and 1.71 (`0x93C04`, `0x891D4`); deadline +250 ticks; experience decay
0.0004 (`0xE32D7`); scoring factor 0.5 (`0xE32A0`).

## Open questions

Resolved in the second pass: the inputs of every net, actions 9, 10 and 11, the group-move
commands, the settings, the unit kinds, individual control, the enemy memory writers, the
numerics, the row-1 measure and the give-up formula.

1. Resolved in the third pass: +0x7C is the morale state and +0x2B8 the item use flag (section 8).
2. Why the user's `BRAIN.DAT` was unchanged after a battle that added 5 experiences. The battle-end
   flags are identified: the rebuild runs unless `0x27A805` (the `DEMO` command-line switch) or
   `0x1B7BAC` (multiplayer) is set, and only when graded experiences were appended this battle
   (`0x27985C`, set by `0x9F680` and `0x9F700`). Nothing checks for a CD. Still open why that
   battle's rebuild left the file unchanged.
3. Resolved: the short stage list is used in battles in alien-owned buildings (section 4).
4. How the second squad number (+0x412) is chosen, and whether v1.0's extra squad-swap calls
   change behaviour. Only `0x966E0` and `0x96748` (v1.0) write +0x412; `0x9A890` is the
   after-give-up regroup, not the chooser.
5. Resolved in the third pass (section 8). Still open there: the exact explosion spread the
   blast evaluation simulates (`0x7BCA0`), the fuse chosen for a throw (`0x58CA0`), the proximity
   mine path search (`0x48350`), morale state 1, and the engine's automatic fire target choice
   (`0x614C0` and the per-tick fire routine), which decides whom an AI unit shoots when the item
   layer has not named a target; and the act routine's handling of a chosen carried clip
   (`0x8D130`, slot test on item +3). With the values of this section a unit carrying a spare
   clip for its gun nearly always picks that clip, so it rarely throws a grenade; whether the
   original behaves so is worth checking in play (aliens carrying spare ammunition and grenades).
6. Resolved in the third pass (section 8). Open: the psi path checks `0x63100` and `0x73780`.
7. Panic and berserk are the morale states of section 8 (`0xB15B0`..`0xB1C70`); the details of
   their moves and of what triggers them are not analysed.
8. Real-time pacing: how the game-speed factor (`0xE6C24`, 4 in real time, 0 in turn-based)
   scales the per-tick work and the give-up chance. (`0x27A805` is the `DEMO` switch, not a
   speed.)
9. The fire-mode order of +0x226 rests on the order in which the panel routine tests the values
   (0, 3, 2, 1) and on the aiming-error factors; confirm with the button sprites.
10. The exact visibility test behind the danger spread (`0x9B9E0`) and the intercept simulation's
    stopping rule (`0x9D760`, constants `0xE3290` = 1.5 and `0xE3298` = -1).
