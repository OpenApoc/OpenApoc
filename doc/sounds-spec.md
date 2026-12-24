# Sounds

Which sounds the original X-COM: Apocalypse plays for alien cries and deaths, explosions and
buttons, where OpenApoc differed. Worked out from the patched GOG programs: `UFO2P.EXE` (the city
program) and `TACP.EXE` (the battle program); CD v1.0 behaves the same. This describes behaviour
only, in our own words. Addresses are those of the GOG programs.

## 1. The sound table

Both programs share one sound table of 215 names, 64 bytes each (`TACP.EXE` file offset `0x2F675C`).
The play routine returns at once for -1.

## 2. Explosions

In `TACP 0x7E000`, the explosion's kind is its payload's damage type (the byte at +0x20 of the
38-byte payload record, OpenApoc's `AgentPayloadData::damage_type`):

| Damage type | Sound |
|---|---|
| 0 smoke, 1 alien gas, 3 stun gas | GASEXPLS |
| 2 incendiary | FIREXPLS |
| 4 explosive | EXPLOSN1 (radius 5 or more), EXPLOSN2 |
| 5 stun (the Stun Grapple) | STUNGRND |
| 6 psionic blast and above | none from this routine |

For damage type 6 the routine returns before it plays a sound or makes the explosion
(`0x7E118`). The only payload of that type is the Psi-Grenade's, and the Psi-Grenade has no price,
so the market never sells it. PSIGRNAD, index 0x95, is played nowhere: the one place that loads
0x95 (`0x4479E`) passes it to a drawing routine as a colour.

**OpenApoc with this change:** DAMAGETYPE_STUN plays STUNGRND. **OpenApoc before:** the Stun
Grapple's explosion was silent. OpenApoc also plays PSIGRNAD for the psionic blast; not changed,
since the original's game never offers the item.

## 3. Aliens

The table at `0x27A884` has, for each unit sound type, 16 bytes: the first sound and the count of
the attack, cry, death and walk sounds:

| Type | Alien | Attack | Cries | Death | Walk |
|---|---|---|---|---|---|
| 1 | Multiworm egg | SPITTER | - | WORMEGG | - |
| 2 | Brainsucker | BRAINSUK | BRNSUKR1-3 | BRNSUKR2 | - |
| 3 | Multiworm | WORMSPIT | MWORM2 | - | GUNK |
| 4 | Hyperworm | WRMATTAK | MWORM1 | HYPWRM01 | HYPWORM1 |
| 5 | Chrysalis | - | SALISCRY | CHRYSALS | - |
| 6 | Anthropod | - | ANTHRPD1-2 | ANTHRPD1 | ANTHROP1 |
| 7 | Skeletoid | - | SKELETLD | SKELETD1 | SKELSTP1-2 |
| 8 | Spitter | SPITTER | SPITTR1-2 | SPITTR1 | SPITTER1-2 |
| 9 | Popper | - | POPPER1-2 | - | POPPER1-2 |
| 10 | Megaspawn | - | MEGTRON | MEGHOWL | MEGTRON1-2 |
| 11 | Psimorph | PSIMORPH | PSIMRPH1-2 | HOWL | - |
| 12 | Queenspawn | QUEENWHP | QUEENSP1 | QUEENSP2 | QUEENSPN |
| 13 | Micronoid | - | - | - | - |

Type 0, every human, has HPAINM1-3 when hurt and HDETHM1-3 at death, and walks with the floor's
footsteps (walk entry -2). The Multiworm's GUNK is a file of the deaths folder.

- Cries (`0x65D70`, a unit's periodic update): it runs for each live, conscious unit once every 18
  battle ticks, half a second of game time (the battle clock counts 36 ticks a second), the units
  spread over the 18 ticks by their number (`0x64B60`). In turn-based play it runs only for the
  units of the side whose turn it is. Each time, a type 1 to 13 with cries cries 1 time in 151,
  one of its cries at random: on average once every 75 seconds of game time. The unit's owner is
  not checked.
- Deaths (`0x60100`): one of the type's death sounds at random; the Multiworm's entry is -1, so it
  dies silently.
- Attack: read only when a leaping Brainsucker lands on a unit (`0x84890`, entered for type 2
  only), which plays BRAINSUK. WORMSPIT, WRMATTAK, QUEENWHP and SPITTER are played all the same, as
  the fire sounds of the aliens' own weapons (the payloads' fire sound, +0x1C). PSIMORPH is in no
  payload and is never played: the Psimorph's attack sound is not a difference.
- Walk (`0x6D5D0`, from the same update): only the first sound of the walk entry; the count is
  never read, so SKELSTP2, SPITTER2, POPPER2 and MEGTRON2 are never played. The step comes from
  the unit's progress through its current tile (+0xEC, 0 to 240 per tile):
  - Multiworm, Hyperworm, Spitter, Popper and Megaspawn: one step a tile, at its start, whatever
    their speed. The Brainsucker counts two a tile, but it has no walk sound.
  - Every other type (humans, Anthropod, Skeletoid and the rest): two steps a tile, at 3/8 and 7/8
    of it; above half its top speed one a tile, on alternate halves by the tile's position. Humans
    alternate the two footstep files of the floor (FTCONC1/2 and the like). No step while the unit
    flies.

**OpenApoc with this change:** the extractor gives the Brainsucker its third cry, the Multiworm
MWORM2 only and no death sound, and the Hyperworm MWORM1. Each alien type has only its first walk
sound, the Multiworm's being GUNK, and the five types above step once a tile
(`AgentType::walkSfxOncePerTile`). `BattleUnit::updateCrying` checks every 18 ticks of game time and
cries 1 time in 151, in turn-based play only on the unit's side's turn. **OpenApoc before:** the
Brainsucker had two cries, the Multiworm both MWORM cries, GUNK as its death and MULTWORM as its
walk sound (never played by the original), the Hyperworm no cry; the Skeletoid, Spitter, Popper and
Megaspawn alternated two walk sounds, every type stepped twice a tile, and every alien not on the
player's side cried on a timer of 8 to 24 x 144 screen updates, whatever the game speed (at 60
frames a second, every 19 to 58 seconds), also 7 times in 8 on the other side's turn.

**Other sounds with no play site**: the battle program plays DOORWHSH when a door opens (`0x4E1A0`)
and the floor's OB sound when an object lands (`0x851F9`, index 0xBA + the map part's sound
number). It never plays DOOR1-5, ALERT1-4, GRAVLIFT, HIT1-3 or SCUTTLE: no fixed index and no
computed one reaches them. PSIONIC1, 2 and 4 and PSIONIC5-7 are played at random for psionic
attacks (`0x87A11`, `0x8897F`). OpenApoc's gravity lift sound is its own new feature, off by
default.

## 4. Buttons

Both programs play BUTTNDRP (index 0x31) when a button goes down, from each screen's generic button
handler (city `0x28564` and seven more, battle `0x39B14` and three more). Neither plays BUTTON1
(index 0x32 or 0x99). **OpenApoc with this change:** its buttons and check boxes play BUTTNDRP on
mouse down. **OpenApoc before:** BUTTON1.

Confidence: high for the tables, the play sites, the step and cry rules. Medium for "above half its
top speed" (the test compares the unit's +0xF8 with half its +0xFE, read as speed and top speed)
and for the side test of turn-based cries.
