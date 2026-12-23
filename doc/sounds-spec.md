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

**OpenApoc with this change:** DAMAGETYPE_STUN plays STUNGRND. **OpenApoc before:** the Stun
Grapple's explosion was silent. (OpenApoc also plays PSIGRNAD for the psionic blast; no play site
for PSIGRNAD was found in the battle program. Not changed.)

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

- Cries (`0x65D70`): a type 1 to 13 with cries cries 1 time in 151 each time it is checked, one of
  its cries at random.
- Deaths (`0x60100`): one of the type's death sounds at random; the Multiworm's entry is -1, so it
  dies silently.
- Attack: read only when a leaping Brainsucker lands on a unit (`0x84890`, entered for type 2
  only), which plays BRAINSUK. So PSIMORPH, QUEENWHP, WORMSPIT and WRMATTAK in this column are
  never played: the Psimorph's attack sound is not a difference.

**OpenApoc with this change:** the extractor gives the Brainsucker its third cry, the Multiworm
MWORM2 only and no death sound, and the Hyperworm MWORM1. **OpenApoc before:** the Brainsucker had
two cries, the Multiworm both MWORM cries and GUNK as its death, the Hyperworm no cry. Not changed:
walk sounds (the Multiworm's GUNK step; the step sites `0x6D6E8` and others play on given animation
frames, which were not traced) and the cry timing (OpenApoc's own timer).

## 4. Buttons

Both programs play BUTTNDRP (index 0x31) when a button goes down, from each screen's generic button
handler (city `0x28564` and seven more, battle `0x39B14` and three more). Neither plays BUTTON1
(index 0x32 or 0x99). **OpenApoc with this change:** its buttons and check boxes play BUTTNDRP on
mouse down. **OpenApoc before:** BUTTON1.

Confidence: high for the tables and the play sites above. Open: the step sound trigger; how often
the cry check runs.
