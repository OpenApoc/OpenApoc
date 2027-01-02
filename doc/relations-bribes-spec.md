# Organisation relations and bribes

How the original X-COM: Apocalypse changes the organisations' attitudes, offers and prices
bribes and settlements, and spreads the relations at new game. Worked out from the patched GOG
city program (`UFO2P.EXE`); CD v1.0 behaves the same. This describes behaviour only: no original
code. Addresses are those of the GOG program.

## 1. Common data and conventions

- `random(n)` (`0x5CD00`) returns 0..n inclusive; n < 0 counts as 0.
- Difficulty d = 0..4 (`0xE0C9C`).
- Organisation indices: 0 X-COM, 1 Aliens, 2 Government, 3 Megapol, 4 Cult of Sirius, 5 Marsec,
  6 Superdynamics, 7 General Metro, 8 Cyberweb, 9 Transtellar, 10 Solmine, 11 Sensovision,
  12 Lifetree, 13 Nutrivend, 14 Evonet, 15 Sanctuary Clinic, 16 Nanotech, 17 Energen,
  18 Synthemesh, 19 Gravball League, 20 Psyke, 21 Diablo, 22 Osiron, 23 S.E.L.F.,
  24 Mutant Alliance, 25 Extropians, 26 Technocrats, 27 Civilian. Almost every loop runs 0..26;
  civilians take no part.
- Relations: three 28 x 28 signed-byte tables, entry [a][b] = a's attitude towards b.
  - `0x16EC28` current relation.
  - `0x16F388` "relation at last check": filled at new game; afterwards only the X-COM column
    ([org][0]) is updated, once an hour for one organisation in turn (section 2.1). Every other
    entry keeps its new-game value for the whole campaign.
  - `0x16F078` X-COM's last known view of a relation, 127 = unknown (filled with 127 at city
    set-up `0x14A30`). Updated when X-COM learns something (a building attacked by a hostile,
    an offer screen, ...). The organisation screen uses it for the "formerly allied with ..."
    lines (37.96-37.106).
- X-COM's own row ([0][*]) is a mirror: `0x5F7E0` copies every org's attitude to X-COM into
  X-COM's attitude to that org and forces X-COM <-> Aliens to -100. It runs after every relation
  change that involves X-COM and at the end of every after-battle step.
- Attitude bands (`0x940E0`): 127 unknown; > 74 allied; > 24 friendly; > -25 neutral; > -50
  unfriendly; otherwise hostile. "Hostile" tests everywhere use `0x92270`: relation <= -50
  (threshold byte `0x1277E4` = -50). "Allied" tests use `0x922B0`: relation >= 75 (`0x1277E5`).
- Run-time organisation records: pointer `0x17FB4C`, stride 0x1B6. They start with the 18-byte
  data record of the executable (table `0xDFDC4`, 28 x 18; OpenApoc's `OrganisationData`):
  +0 type, +2 raiding strength (u32), +6 tech level, +7 average guards, +8 funds, +0xC weekly
  income, +0x10 rebuilding rate. +0x11 = taken over by the aliens,

## 2. Bribes, settlements and alliances

### 2.1 Hourly bribe offer `0x97170`

One organisation per hour, index `0x127998` cycling 0..26 (so each is checked every 27 hours). For
organisation i, with r = relation[i][X-COM] and L = relation-at-last-check[i][X-COM]:

- Offered when L - r > 15 (r fell by more than 15 since i's last check), r < 25, i is not under
  alien control, i is not the Aliens, and random(100) > 10 x (d + 1).
- Cost = max(1, trunc(-r / 2)) x (d + 1) x (F / 10) / 100 + 1000 d + 1000 + random(2000 d + 4000),
  with F = |funds of i| clamped to 1,000..400,000 (integer steps in that order).
- Screen `ufodata/dip_rift.pcx`: title "DIPLOMATIC RIFT" (37.142), date, the organisation's name,
  the text "We are unhappy with the recent activity of your organization and request
  compensation to restore normal diplomatic relations. If you do not comply your craft and Agents
  may be subject to hostile actions." (string at `0xF35EA`), "Pay: $ cost ?", a "Pay
  organization" button (22.127) and two closing buttons (Escape, Enter). Only "Pay organization"
  pays. Too little money: "Not enough money" / "You cannot afford to pay off this
  organization." (19.14, 20.14).
- Paying: r < 0 becomes 0, otherwise r + 25 (no cap needed, r < 25); X-COM's attitude to i is set
  to 0 if negative; cost moves from X-COM to i; i's queued events against X-COM are cancelled.
  Plain writes: no ripple.
- In every case (offered or not) L is then set to the current r and the index moves on.

### 2.2 Improve relations ("OFFER CASH SETTLEMENT", `0x977F0`)

From the organisation screen's "Offer settlement" (38.158). The step is the smallest multiple of
5 that moves r into the next band up (0 when already allied). Price = step x (d + 1) x (F / 10) /
100 + 3000 d + 5000 (the bribe's formula with the random term at its maximum and the steps in
place of -r / 2). Text "It will cost: $price to improve relations to: band". Not offered (price
set above X-COM's funds) when i is under alien control (22.119) or allied with the Aliens
(relation[i][Aliens] >= 75; 22.120 "Whilst X-COM continue to oppose our Alien friends ...");
allied with X-COM shows 22.118. Paying: r += step (capped at 100), X-COM's attitude raised to r
if lower, money moved, i's queued events against X-COM cancelled; the screen stays open for the
next step.

### 2.3 Daily alliance offer `0x97E80`

From the day loop (`0x105D0`), for i = 0..26. Conditions:

- r rose by more than 15 since i's last hourly check (r - L > 15), **or** more than two
  organisations are hostile to both X-COM and i (`0x98090`: count of s with relation[X-COM][s]
  <= -50 and relation[i][s] <= -50);
- and r > 24 (friendly) and r < 75 (not yet allied);
- and i has a living leader: an agent record (`0x144918`, 180 x 0xCE) with +0x21 = i, role +0x22
  = 6, in use (+0x7D != -1) and +0x20 = 0 (`0x7AD00`).

Yes/No dialog titled "Diplomacy" (37.93): "An alliance with X-COM has been requested by: <leader's
name>, <organisation>". Yes: relation[i][X-COM] and relation[X-COM][i] = 100 (both also marked
known). No: nothing. The check does not update L, so with the shared-enemies condition the offer
comes back every day until accepted or the conditions change.

### 2.4 `0x98100` (the "rift step")

Called after an accepted alliance with (X-COM, i). It changes no relation: for every organisation
s that both X-COM and i are hostile to, it copies relation[X-COM][s] and relation[i][s] into the
known table, so the common enemies show up on the organisation screen.

**Confidence/open:** sure. Open: what role 6 and agent +0x20 are exactly (leader/VIP and "alive"
are our reading).

**Finding (2026-12-23): the alliance offer never fires in practice.** The leader test looks for a
person record with role 6. Records are created by one routine (`0x79350`), whose role parameter is
0 at all twelve call sites (recruits, new-game staff, hybrids, androids). After a battle, a person's
role is copied from its battle unit only for X-COM's own staff (`0xB2F84`). No instruction writes 6
to the role byte. So no organisation ever has a living leader, and the offer is never made. OpenApoc
keeps having no alliance offer.

**OpenApoc with this change:** as above, with the hourly check in turn (OpenApoc's turn order is
that of the organisation ids, not the original's indices), the cost with |funds|, settlements in
steps of 5, cancelling queued events, and the "not enough money" reply. **OpenApoc before:** bribe
roll daily for every organisation with a daily delta; cost formula equal except |funds| (OpenApoc
uses the signed balance) and the "relation > 25" cut-off (original r < 25, so 25 is excluded too).
`costOfBribeBy` raises exactly to the band edge (original: steps of 5, which overshoots, e.g. -60
needs +15 because -50 is still hostile), and its band edges are different (section 3). No alliance
offer at all. 

## 3. Relation change per cause

**Routine `0x5F830(a, b, change)`:** relation[a][b] += change, clamped to -100..100. Nothing
happens when a is X-COM, when a = b, or when b is the Aliens and a is the Cult of Sirius or under
alien control. **Ripple** (human city only): for every s other than a, b and X-COM (and other than
the Cult when b is the Aliens; the alien-control test wrongly looks at a, not s):
relation[s][b] += trunc(h x change / 100), h = trunc(relation[s][a] / 2), halved again (towards
zero) if negative. The ripple is dropped (not clamped) for s when the result would reach -100 or
100. Then X-COM's row is mirrored if a or b is X-COM.

Call sites:

| Where | Cause | Change |
|---|---|---|
| `0x5592E` | A projectile destroys a vehicle | victim's owner -> shooter's owner -10 (owners differ, shooter still exists) |
| `0x55947` | same | shooter's owner -> victim's owner +2 (shooter not X-COM) |
| `0x5802A` | A projectile brings a vehicle below its crash threshold (first time) | victim's owner -> shooter's owner -20 |
| `0x56226` | Deliberate attack on a building (shooter ordered to attack this building, or X-COM's selected craft in attack-building mode): tile destroyed | owner -> attacker -25; then attacker -> owner +5 raw when attacker is not X-COM/Aliens and below 95 |
| `0x56287` | Deliberate attack, tile only damaged; or accidental hit that destroys a tile | owner -> attacker -5 |
| `0x41A66` | Overspawn smashes into a building | owner -> Aliens -25 (OpenApoc's Overspawn does not walk into buildings yet) |
| `0xB5014` | X-COM investigates a human-city building that has no aliens (battle kind 0, at battle start) | owner -> X-COM -(5 + d) |
| `0xB4183`, `0xB4437` | After a building battle or raid in the human city | owner -> X-COM by the damage done (not part of this change) |
| `0xB4075` | Food Chamber won | Mutant Alliance -> Aliens -50 (not part of this change) |
| `0x92970` (7 sites) | Organisation events | not part of this change |

Direct writes (no ripple): an organisation not hostile to X-COM whose projectile hits an X-COM
vehicle makes X-COM's attitude to it -50 (`0x55A78`; the next mirror overwrites it); X-COM's
"Raid building" set-up (battle kinds 3 and 4, in `0xACDC0`) sets the owner's attitude to X-COM to -60
when higher; alien takeover (`0x6FE10`): Aliens <-> org 100, org <-> X-COM -100, org <-> every
other alien-controlled org 90; bribes, settlements, alliances (section 2); the event raw adds; and
the organisation screen's attitude button (`0x93741`) cycles X-COM's own stance 100 -> -100 ->
-49 -> 0 -> 50 -> 100 (overwritten by the next mirror).

An ordinary hit on a vehicle that neither destroys nor downs it changes no relation.

**Confidence/open:** sure for the amounts; "deliberate" is the shooter-order test just before `0x56170` in `0x54990`.
Open: battle kind 4's origin.

**OpenApoc with this change:** as above. The "deliberate" test is OpenApoc's: manual fire, or an
attack-building order (any building). The +2 back on a destroyed vehicle is from the attacker's
owner. **OpenApoc before:** bands differ at the edges (OpenApoc: hostile below -50, unfriendly below
-25; original: hostile at -50 and below, unfriendly at -25 and below), so an organisation at exactly
-50 is not hostile in OpenApoc. Vehicle downed: -5 if already hostile else -30 (`vehicle.cpp:2029`);
original -20 when downed, -10 more (+2 back) when destroyed. Scenery: -5 per hit, -20 when destroyed
(`scenery.cpp:1170`); original -5/-25 for deliberate attacks, 0/-5 for accidental hits.
Investigation without aliens: -(5 + d) without ripple (original with ripple). The ripple itself
matches but lacks the Cult/alien-control exception, and OpenApoc lets X-COM's own row be changed
before mirroring.

## 4. New-game relation spread `0x99710`

For a = 1..26 and b = 0..26 (X-COM's row and the civilians untouched): v = starting relation
(`0x12799C`); entries equal to 100 are copied unchanged. Otherwise:

1. v += random(20) - 10 (-10..+10).
2. If d > 0: towards X-COM (b = 0) v += 10 - 5d (+5, 0, -5, -10 for d = 1..4; Beginner gets
   nothing, less than Easy); towards others: if v > 0, v += random(3d); else, unless b is the
   Aliens, v -= random(5d).
3. Clamp to -100..100 and store in both the current and the last-check table.

X-COM's row keeps the table values (100, -100, 75, 75, -30, 0, ...) until the first mirror.
The starting table is at `0x12799C` (v1.0 file offset `0x189040`).

**Confidence/open:** sure.

**OpenApoc with this change:** as above. **OpenApoc before:** `gamestate.cpp` applied the difficulty
step first and the ±10 after, and treats 0 as positive (original: the sign test is on the jittered
value and 0 is worsened).