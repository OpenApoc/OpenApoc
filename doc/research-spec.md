# Research tree: behaviour of the original game

Reverse-engineered behaviour notes, written from analysis of the original executables. They contain
no original code, decompiler output or disassembly; the raw analysis artifacts stay in the private
reverse-engineering workspace and must not be copied into OpenApoc.

## Source

- Analysed in the patched GOG build (`UFO2P.EXE` SHA-1 `e7488bf3de2efeaa3c1c72d3763eeeb35f727c56`),
  2026-12-23. Addresses are GOG addresses unless marked v1.0.
- Checked against CD v1.0 (`UFO2P.EXE` SHA-1 `6be861d611548f5a00b0b3bc49a82ed29d25fd4a`): the
  research table is byte-identical and at the same address; the availability check (v1.0
  `0xAA7A8`) and the item use at the start of research (v1.0 `0xABBBC`) have the same logic and
  constants. Other v1.0 twins: research list `0xA97A8`, hourly progress `0xAAC88`.
- Prompted by a review of OpenApoc's research tree against the original, 2026-12-23.

## Summary

- Every topic has three item slots and three topic slots, each combined by its own rule: all,
  any, "(1 and 2) or 3", "(1 or 2) and 3", or never. OpenApoc now reads the topic rule from the
  table; the item rules are in its patch (see "Comparison with OpenApoc").
- About 30 topics have the "never" rule and appear only through game events: winning a UFO
  battle, recovering a Probe or Scout, winning in an alien building, entering the alien dimension,
  destroying the Overspawn. Three more have hard-coded rules (The Alien Life Cycle, The Real Alien
  Threat, Advanced Biochemistry Lab).
- Three topics can never be researched: Advanced Alien Containment, Dimension Destabiliser and
  One way to win.
- Starting work on a topic uses up the items it needs, equipment as well as aliens. A live alien
  leaves its corpse at once. A Brainsucker pod gives a live Brainsucker, and a live Multiworm also
  gives four live Hyperworms.
- Research advances once per game hour by the sum of the skill of the assigned scientists who are
  at their base and at full health; there is no research or manufacturing while the alien
  dimension is the current city.
- The ten alien buildings are opened in a fixed chain; the research before each one grows from
  30,000 to 48,000 man-hours along the chain.

## The topic record (confidence: high)

99 records of 28 bytes at `0xDD7DC`, in the order of OpenApoc's research names. OpenApoc reads them
in `tools/extractors/common/research.h` with the field names in brackets (named after this
analysis; before this change the rules were `unknown1`/`unknown2` and the item slots `prereqType`,
`unknown3`, `prereq`, `leadsTo1`, `leadsTo2`).

| Offset | Size | Field |
|---|---|---|
| +0x00 | u8 | lab size: 0 small, 1 large (`labSize`) |
| +0x01 | u8 | rule for the item slots (`itemRule`) |
| +0x02 | u8 | rule for the topic slots (`topicRule`) |
| +0x03..+0x05 | u8[3] | kind of item in slots 1-3 (`itemType`) |
| +0x06 / +0x08 / +0x0A | i16[3] | item in slots 1-3 (`item`) |
| +0x0C..+0x10 | i16[3] | topic in slots 1-3, -1 for none (`prereqTech`) |
| +0x12 | u16 | score |
| +0x14 | u32 | man-hours |
| +0x18 | u8 | lab type: 0 biochemistry, 1 quantum physics |
| +0x19 / +0x1A | u8 / u16 | Ufopaedia group / entry |

Rules (both kinds of slot): 0 all, 1 any, 2 "(1 and 2) or 3", 3 "(1 or 2) and 3", 4 never.
An empty slot counts as met under "all" and the mixed rules, and does not count under "any".
"Never" for the topic slots makes the topic unavailable whatever the items are; it can still be
opened by the flag below. No topic uses "never" for items, and none uses the mixed rules.

Item kinds: 0 vehicle equipment, 1 soldier equipment, 2 a third store (used by no topic), 3 alien,
0xFF empty slot. Items are counted in the store of the base being viewed.

Alien ids for kind 3 (inferred from the topic each id belongs to; 13 and 28 have confidence
medium): 0 multiworm egg, 1 brainsucker, 2 multiworm, 3 hyperworm, 4 chrysalis, 5 anthropod,
6 skeletoid, 7 spitter, 8 popper, 9 megaspawn, 10 psimorph, 11 queenspawn, 12 micronoid,
13 brainsucker pod, 14 overspawn; 15..29 are the same order dead (28, a dead pod, is used by no
topic). This order differs from the species order of the city tables. The base record keeps two
counts per id (base +0x21E and +0x25A); an alien is present if either is non-zero. Only the first
count is ever filled: battle loot adds to it alone, and the second is only cleared (new base, new
game) or changed by the research code itself, which takes from it first when it is non-zero. The
containment screen shows the sum and the space check counts both. In play the second count is
always 0 (perhaps meant for Advanced Alien Containment, which can never be researched), so a single
store, as in OpenApoc, behaves the same.

## Per-topic state (confidence: high)

99 records of 10 bytes at `0xDE2B0`, saved with the game:

| Offset | Size | Field |
|---|---|---|
| +0 | u8 | opened by an event (see below): makes the topic available whatever its slots say |
| +1 | i8 | base of the lab working on it |
| +2 | i8 | lab working on it; -1 none, 99 finished |
| +4 | u32 | man-hours done |
| +8 | u8 | complete |

## When a topic is available (`0xAB240`, confidence: high)

A topic is available when its item slots meet their rule and its topic slots meet theirs, or its
"opened" flag is set, or a debug flag (`0xE0CA8`, built in 0) is set. Then three topics are
overridden:

- The Alien Life Cycle (37) is also available once Multiworm Autopsy, Multiworm, Hyperworm Autopsy,
  Hyperworm, Chrysalis Autopsy, Chrysalis (12-17) and The Alien Genetic Structure (36) are all
  complete.
- The Real Alien Threat (38) is available once the 24 topics from Brainsucker Autopsy to Micronoid
  (8-31) are all complete.
- Advanced Biochemistry Lab (44) is available once any of the 27 topics from Brainsucker Pods to
  Queenspawn (7-33) is complete.

All three have "never" as their table rule, so these overrides are the only way to them.

## The research list (`0xAA2A0`, confidence: high)

For a biochemistry or physics lab the list shows, from topics of the lab's type that are not
complete: the topic this lab works on; topics another lab works on (marked, not selectable);
available topics that need a large lab when this one is small (marked); and every other topic
that is available or already has man-hours done (so a started topic stays listed after its items
are gone). Completed topics of that type follow at the end.

## Starting work: items are used up (`0xAC610`, confidence: high)

The research screen does this when the player leaves it with OK (`0xA6360`, which also runs after
a "research complete" message): for every topic that has a lab, no man-hours yet, and a scientist
assigned to that lab at that base (wounded or not), the items are taken from that base's store,
once, and the man-hours are set to 1. An item that is no longer in store is skipped, so no count
goes below zero.

- "all": one of every item listed;
- "any": one of the first listed item in store;
- "(1 and 2) or 3": items 1 and 2 if both are in store, else item 3;
- "(1 or 2) and 3": used by no topic, not checked.

Equipment is used up too (the Disruptor Gun researched is gone). Aliens are taken from the second
count first. For each live species that was used up, the same count gains one of that species
dead (id + 15), except that a used Brainsucker pod gives a live Brainsucker; a used live Multiworm
also adds four live Hyperworms.

## Progress (`0xAB720`, confidence: high)

Once per game hour, in the hourly work of the clock (`0x4AB30`, also `0x4AAB0`). `0xD5060` is the
current city (0 Mega-Primus, 1 the alien dimension); while it is non-zero the whole hourly economy
step is skipped: research (`0xAB720`), manufacturing (`0xABEC0`) and seven other hourly routines
(`0x6F3C0`, `0x6F800`, `0x97170`, `0x967E0`, `0x6CA40`, `0x6FD20`, `0x10390`, not identified and
not compared; they are outside the research tree). Every scientist assigned to the lab and able to
work adds their biochemistry or quantum physics skill to the topic's man-hours. Able to work
(`0xAB6D0`, the same check for engineers in manufacturing): in a building, that building is the
home base, in the current city, and current health (agent +0x3C) equal to maximum health (+0x3B).
So a wounded scientist or engineer does no work until fully healed (the daily agent update
`0x6C020` heals current health towards the maximum). A debug flag
(`0xE0CC4`) completes topics at once. When man-hours reach the topic's total:

- the topic is complete and its lab is freed;
- completing Advanced Security Station, Advanced Biochemistry Lab, Advanced Quantum Physics Lab,
  Advanced Alien Containment or Advanced Workshop (43-47) allows that facility;
- if item slot 1 holds vehicle or soldier equipment, that item's "unknown" flag is cleared
  (per-item bytes at `0x183B0A` for vehicle equipment and `0x183B3B` for soldier equipment, set
  at game start from a table, saved with the game). The flag decides whether the item's
  Ufopaedia entry and details can be opened from the equipment and base screens. It does not
  affect what can be researched; comparing it with OpenApoc's per-item research links belongs to
  the equipment rules, not to this spec;
- the usual message and Ufopaedia offer follow.

## Manufacturing (`0xAB090`, confidence: high)

43 records of 0x32 bytes at `0xDE690`, one per product, in a fixed order (Dimension Probe,
Bio-Transport, Explorer, Retaliator, Annihilator, the vehicle weapons and bombs, the vehicle
devices, the Toxigun and its clips, the Alien Gas weapons, the soldier weapons and devices, then
the five Disruptor armour pieces). +0x00 u8 enabled, +0x02 u32 man-hours, +0x0A u8 topic rule,
+0x0C i16[3] topics, +0x28 i32 cost, +0x30 u8 workshop size. A product can be made when it is
enabled and its topics meet the rule (the same rules as research; every product uses "all").
Record 37 (18,000 man-hours, $1,400) is disabled and has no topics.

## Topics opened by events (confidence: high unless marked)

The "opened" flag is set by:

| Event | Where | Topics |
|---|---|---|
| A UFO battle won | `0xB3FA0`, scenario 3 | Alien Propulsion System, Alien Control System, Alien Energy Source (75-77) and "UFO type N" (78 + UFO type) |
| A crashed Probe or Scout recovered (no battle; UFO types 1 and 2) | `0xACB00` mission kind 1, `0xB3CD0` | "UFO type 1" or "UFO type 2" only |
| A battle won in an alien building | `0xB3FA0` then `0xB52A0` | the building's topic (table below) |
| The alien dimension becomes the current city | `0x6E080` | The Alien Dimension (1) |
| An X-COM vehicle enters a dimension gate leading to Mega-Primus (city 0), unless `0xE0C9E` is set (a word only ever read, by this check and by a screen; never written by code) | `0x3AC90` | The Alien Dimension (1) |
| The Overspawn (vehicle type 33) destroyed | `0x57A80` | Overspawn Autopsy (34), without a corpse |

Vehicle +0x174 is the city a vehicle is in (0xFF in transit) and +0x172 the city it is going to;
the gate sets both. Since the view moves to the alien dimension as soon as an X-COM vehicle
crosses, the gate case only repeats the city-switch case.

Each topic's Ufopaedia group and entry (+0x19 / +0x1A) were compared with OpenApoc's
`ufopaedia_entry`: all match (the alien building entries are numbered by building function, as the
picture names `00incuba` .. `09dimgte` show) except Dimension Shifter, which OpenApoc had none for.

Nothing opens Advanced Alien Containment (46), Dimension Destabiliser (60) or One way to win (98),
and their table rule is "never", so they can never be researched. (46 lists Advanced Quantum
Physics Lab as a slot, but the rule makes it unused.) The second "Overspawn Autopsy" record (35) is
the live Overspawn's topic: it needs a live Overspawn, which no event gives.

Dimension Gates (0) and Bio-Transport Module (69) have no requirements and are available from the
start.

### Alien buildings

Records 88-97 are the alien building topics, one per building function: record 88 + function.
A building of function f can be raided when record 88 + f is complete and the building's own
"won" topic is not yet opened (`0x4A1E0`, also `0xB5320`). Winning there opens the next record:

| Order | Building (function) | Needs record (man-hours) | Winning opens |
|---|---|---|---|
| 1 | Sleeping Chamber (4) | 92 (30,000), itself needs The Alien Dimension | 90 |
| 2 | Food Chamber (2) | 90 (32,000) | 94 |
| 3 | Alien Farm (6) | 94 (34,000) | 96 |
| 4 | Maintenance Factory (8) | 96 (36,000) | 88 |
| 5 | Incubator Chamber (0) | 88 (38,000) | 95 |
| 6 | Control Chamber (7) | 95 (40,000) | 89 |
| 7 | Spawning Chamber (1) | 89 (42,000) | 93 |
| 8 | Organic Factory (5) | 93 (44,000) | 91 |
| 9 | Megapod Chamber (3) | 91 (46,000) | 97 |
| 10 | Dimension Gate Generator (9) | 97 (48,000) | - |

The order is also the order of the buildings in `ALBUILD.BLD`. Each record's Ufopaedia entry
(group 8, entry f) describes the building it gives access to.

## Topic rules

Topics not listed need one of their item (the alien, alive or dead, for the alien topics 7-35;
the device or weapon named after the topic for the equipment topics) and, where the table gives
any, all the topics in their slots. Listed are the topics with another rule, and Dimension
Shifter, which OpenApoc hid:

| Topic | Topic rule | Item rule |
|---|---|---|
| The Alien Dimension (1), Alien Propulsion / Control / Energy (75-77), UFO types (78-87), alien buildings except 92 | never | |
| The Alien Genetic Structure (36) | any of Multiworm Egg Autopsy, Multiworm Autopsy, Hyperworm Autopsy | |
| The Alien Life Cycle (37), The Real Alien Threat (38), Advanced Biochemistry Lab (44) | never, with the overrides above | |
| Advanced Security Station (43) | any of Light Disruptor Beam, Medium Disruptor Beam, Disruptor Inversion Bomb | |
| Advanced Quantum Physics Lab (45) | any of Alien Propulsion System, Alien Control System, Alien Energy Source | |
| Advanced Alien Containment (46), Dimension Destabiliser (60), One way to win (98) | never (no event either) | |
| Light Disruptor Beam (62) | | any of Light, Medium, Heavy Disruptor Beam |
| Medium Disruptor Beam (63) | Light Disruptor Beam | any of Medium, Heavy Disruptor Beam |
| Small Disruption Shield (70) | Medium Disruptor Beam | any (one item) |
| Dimension Shifter (74) | Teleporter | the Dimension Shifter |

## Comparison with OpenApoc

Compared on 2026-12-23 against OpenApoc master; every difference below is fixed by the change that
added this spec (`tests/test_research.cpp` checks them), except where noted. OpenApoc builds the tree from the extracted table and the
hand-written `data/common_patch/gamestate/research.xml`, which adds item needs, the overrides and
hidden `RESEARCH_UNLOCK_*` topics completed by events. Man-hours, lab sizes, lab types and the slot
topics come from the table and matched before. So did: the alien and equipment item needs; the
per-hour skill sum (OpenApoc advances once per game hour too); started topics staying listed;
Dimension Gates and Bio-Transport Module at the start; The Real Alien Threat; facilities allowed by
43-47; the three topics that can never be researched (hidden in OpenApoc); the alien building
order and its Ufopaedia entries; and winning a UFO battle or an alien building opening its topics.

Differences, as they were, and the fix:

1. **"Any" rules taken as "all"** (The Alien Genetic Structure, Advanced Security Station,
   Advanced Quantum Physics Lab, where the patch's "any" list also kept the extracted "all" one).
   The extractor reads the topic rule; "never" adds no slot topics.
2. **Item "any" rules.** Light and Medium Disruptor Beam needed their own beam. Item needs gained
   an ordered `vehicleItemsAnyOf` list: one of them is needed and the first in store is used up.
3. **Equipment was not used up.** The patch now uses up the weapon or device researched.
4. **Remains** came when research completed, and a Multiworm gave no Hyperworms. They now come
   when the items are used up; `AEquipmentType::bioOffspring` gives the Multiworm's four.
5. **Alien building research was scrambled**: building i in `ALBUILD.BLD` took record 88 + i,
   so each step had another building's man-hours and score (Sleeping Chamber 38,000 instead of
   30,000, and so on). The extractor now gives `RESEARCH_ALIEN_BUILDING_i` the record of building
   i's function (keys and Ufopaedia entries unchanged), and the first one needs The Alien Dimension
   from the record instead of the patch. Their names were also shown as "Alien building 1".."9"
   (made unique by the string loader); they are all "Alien building" now.
6. **Probe and Scout recovery** opened the three alien craft topics; it opens only the UFO type.
7. **A lost UFO battle** opened the UFO's topics (`Battle::exitBattle`); it needs a victory.
8. **The Alien Life Cycle** did not need The Alien Genetic Structure.
9. **Advanced Biochemistry Lab** did not count Brainsucker Pods.
10. **Dimension Shifter** was hidden with no item need; it needs a Dimension Shifter in store and
    Teleporter, and opens the Ufopaedia entry `PAEDIAENTRY_DIMENSION_SHIFTER`.
11. **Overspawn Autopsy** needed a dead Overspawn, which nothing gives. Its only need is now the
    hidden topic `RESEARCH_UNLOCK_OVERSPAWN_AUTOPSY`. OpenApoc does not put the Overspawn (vehicle
    type 33) in the city yet; when it does, destroying it by damage (`Vehicle::applyDamage`, where
    health reaches 0) should complete that topic. (The original also accepts a dead Overspawn in
    store; none can be had.)
12. **Item use timing.** Items were taken when the topic was picked; they are now taken by
    `Lab::startProjects` when the research screen closes, for topics with a scientist assigned,
    which also sets the first man-hour. Only what is in store is taken.
13. **Dimension Missiles** needed only the launcher topic for manufacture; both topics now.
14. **Dimension Shifter manufacturing** was out of reach (follows from 10).
15. **Research in the alien dimension.** `GameState::updateEndOfHour` no longer updates labs
    (research and manufacturing) while the alien dimension is the current city.
16. **Wounded scientists** (found while settling the open questions) counted in OpenApoc;
    `Lab::getTotalSkill` now leaves out agents below full health, for engineers too.

Not changed: the other hourly routines the original skips in the alien dimension (outside the
research tree, not compared), and the per-item "unknown" flags (equipment rules).

## Open questions

None left for the research tree. The follow-ups outside it are named above: the seven other
hourly routines skipped in the alien dimension, and the per-item "unknown" flags against
OpenApoc's equipment research links.
