# Organisation events, vehicle purchases and police

How the original X-COM: Apocalypse plans and runs the organisations' actions against each other,
buys their armed vehicles, and replaces lost police. Worked out from the patched GOG city program
(`UFO2P.EXE`); CD v1.0 behaves the same. This describes behaviour only: no original code.
Addresses are those of the GOG program. Relation changes and their ripple are in
doc/relations-bribes-spec.md.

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
    ([org][0]) is updated, once an hour for one organisation in turn
    (doc/relations-bribes-spec.md 2.1). Every other
    entry keeps its new-game value for the whole campaign.
- X-COM's own row ([0][*]) is a mirror: `0x5F7E0` copies every org's attitude to X-COM into
  X-COM's attitude to that org and forces X-COM <-> Aliens to -100. It runs after every relation
  change that involves X-COM and at the end of every after-battle step.
- Attitude bands (`0x940E0`): 127 unknown; > 74 allied; > 24 friendly; > -25 neutral; > -50
  unfriendly; otherwise hostile. "Hostile" tests everywhere use `0x92270`: relation <= -50
  (threshold byte `0x1277E4` = -50). "Allied" tests use `0x922B0`: relation >= 75 (`0x1277E5`).

## 2. Organisation events

### 2.1 Daily planner `0x92550`

Called once a day from the facility/day step (`0x6BC00`). For each organisation s = 2..26 and each
target c = 0..26 except the Aliens:

1. **Own strength A.** The organisation's headquarters: the first building it owns whose
   +0xC9 byte is set (`0x92460` with flag `0x1277E8`). If it has none, a random building it owns.
   A = (that building's current workforce +0xC2 / 100, integer) x guards² (org +7). An
   organisation with no building at all uses its raiding strength (+2) / 100 instead of the
   workforce term. Computed once per s.
2. Skip c unless s is hostile to c (relation[s][c] <= -50) and c owns at least one building.
   **Target strength B** = (workforce of a random building of c / 100) x guards of c ².
   Integer division: any building with fewer than 100 workers counts 0.
3. **Roll.** Needs a free slot in the 10-slot event queue (`0x13E280`, 8 bytes each: attacker,
   kind, target, timer). With drop = max(1, relation-at-last-check[s][c] - relation[s][c]), the
   event happens when drop > random(counter). The counter (`0x1277A4`, saved in the save game,
   0 at new game) is set to 80 - 2d after every success and decreases by 1 after every failure
   (also when the queue was full). For targets other than X-COM "last check" is the new-game
   value; for X-COM it is the value at that organisation's last hourly check.
4. **Row:** 0 when A < B; 2 when A > 2B (never for Megapol); otherwise 1.
5. **Column 0..9** from `0x636D0(9, 3)`: the sum of three random(9) draws minus
   trunc((4 - d) x 9 / 4) (9, 6, 4, 2, 0 for d = 0..4), redrawn until it lies in 0..9. Easy
   difficulties centre on the middle columns; Superhuman pushes towards column 9.
6. **Table:** `0x1277A8` ("aggressive") for Megapol, Psyke, Diablo, Osiron and any organisation
   under alien control; `0x1277C6` for the rest.

   | Table / row | columns 0..9 |
   |---|---|
   | aggressive 0 | 9 8 9 8 9 8 1 2 6 2 |
   | aggressive 1 | 9 8 1 6 9 1 1 2 2 3 |
   | aggressive 2 | 8 9 1 6 2 2 2 3 6 6 |
   | normal 0 | 9 9 9 9 8 8 9 8 9 2 |
   | normal 1 | 9 9 8 9 8 9 8 8 8 2 |
   | normal 2 | 9 8 9 9 9 8 8 1 1 2 |

   For example, normal table row 1 at d = 2 gives incite 58 %, treaty 26 % and raid 16 %.
7. **Queued event** (kind value from the table): 1 attack, 2 raid, 3 storm and 6 illegal flyers
   take a random building of c as target; 8 (incite) takes c itself; 9 (treaty) takes c only when
   c is also hostile to s, otherwise nothing is queued. Kinds 4, 5, 7 and 10 do not occur in the
   tables (7 would need a building of s and target another random building of c; its effect is
   empty). Timer = random(240) + 10 five-minute steps (50 minutes to about 21 hours).

### 2.2 Five-minute queue `0x92970`

Runs only in the human city. Each slot's timer counts down; at 0 the event fires and the slot is
freed. o below is the owner of the target building, a the attacker.

| Kind | Name | Effect |
|---|---|---|
| 1 | Attack | Nothing if o is X-COM. Otherwise log "Organization attacked: o  Attacked by: a" at the building; relation[o][a] -5 (with ripple, doc/relations-bribes-spec.md 3); relation[a][o] +2 (raw add, no clamp, no ripple). No damage is done. |
| 2 | Raid | If the building holds an X-COM base: a base raid by a is queued (`0x127798` = 1, building `0x12779C`, attacker `0x1277A0`; started by the per-minute step `0x9A420` as a base defence); the -25 relation change it attempts is a no-op because o is X-COM. Else, if o is X-COM, nothing. Else log "Organization raided: o  Raided by: a"; relation[o][a] -15 (ripple); relation[a][o] +7 (raw). |
| 3 | Storm | As raid, with "Organization stormed: ... Stormed by:", -25 (ripple) and +12 (raw). |
| 6 | Illegal flyers | Two passes; each launches the first vehicle type (index order) that flies (type +2 = 1), is armed (aggressiveness +0x42 > 0) and of which a has more than one in stock, from a random building of a, named "Illegal vehicle" (37.91), mission type 1, 10 legs, the event's building as target. If at least one flew and the last one launched is not a police hovercar: message type 15 "An illegal flyer has been detected." on that vehicle; at a game speed above 6 the speed drops (`0x50A80`). No relation change. |
| 8 | Incite | Finds w, the organisation a likes least (minimum of relation[a][*], ties keep the lower index, starting with the Aliens). Nothing if w = a. If c likes a more than it likes w (relation[c][a] > relation[c][w]): relation[c][w] -25 with ripple. No message. Against X-COM it does nothing (X-COM's row cannot be changed). |
| 9 | Treaty | Only when neither side is X-COM or the Aliens. Log "Treaty signed: c, a". relation[c][a] += (-50 - relation[a][c]) with ripple; then if relation[a][c] <= -50 it is set to -45. |

Paying a bribe or a settlement (doc/relations-bribes-spec.md 2) removes every queued event of that organisation aimed
at X-COM (`0x970F0`: kinds 1-7 by the target building's owner, 8-10 by the target org).

Against X-COM only three things matter: raids and storms that hit a building with a base (base
defence), illegal flyers, and nothing else (attack, incite and treaty are no-ops or excluded).

**Confidence/open:** sure (disassembly, both dispatch tables decoded). Open: what building flag
+0xC9 is (headquarters is our reading).

**OpenApoc with this change:** as above, except for the headquarters (OpenApoc has no headquarters
flag, so the source is a random building of the organisation) and the raiding-strength fallback for
an organisation without buildings (it plans nothing). The base raid still destroys an empty base at
once, and the illegal flyers are OpenApoc's own (unchanged). **OpenApoc before**
(`Organisation::setRaidMissions`, `RaidMission::execute`): the same timer, counter and drop rule;
differences: source building random (original: headquarters first), no /100 truncation, its own
probability tables with a "None" outcome (the original always picks a kind), no incite event, no
10-slot limit, "militarized" covers the same four organisations but not alien-controlled ones, an
attack on an X-COM building still changes relations and posts, treaty sets both sides to -50
(original: c's attitude moves by -50 - a's attitude, a's attitude to -45), victim changes without
ripple, and the base raid destroys an empty base at once (original queues a base defence that the
per-minute step starts).

## 3. Organisation vehicle purchases `0x967E0`

Hourly (and twice at new game). For each organisation s = 2..26:

1. h = 2 x (number of organisations j = 0..26, j != s, j != Aliens, that s is hostile to).
2. Budget = funds x (share[s] + h) / 100; funds -= budget. Share (`0x127804`): Government 0,
   Megapol 55, Cult 30, Marsec 10, Superdynamics 2, General Metro 2, Cyberweb 6, Transtellar 3,
   Solmine 5, Sensovision 4, Lifetree 5, Nutrivend 2, Evonet, Sanctuary, Nanotech, Energen,
   Synthemesh, Gravball 4, Psyke, Diablo, Osiron 60, S.E.L.F. 20, Mutant Alliance 20,
   Extropians 5, Technocrats 5. Negative funds give a negative budget and buy nothing.
3. 50 picks: type = list[random(19)], Megapol's list `0x1278C4` (police hovercar x6, Griffon x3,
   police car x5, Valkyrie x3, Hawk x3), everyone else `0x127874` (Phoenix x7, hoverbike x3,
   Valkyrie x5, Hawk x5). Bought when stock < cap and current market price <= budget: stock + 1,
   budget -= price. The market's own stock is not touched.
4. Caps (`0x127914`): police hovercar 15, Phoenix 7, hoverbike 4, Valkyrie 4, Hawk 2, police
   car 15, Stormdog 4, Wolfhound 2, Blazer 2, Griffon 1, all others 0.
5. The rest of the budget goes back to funds.

Then **fleet strength** (+0x12) of every organisation but the Aliens = sum of aggressiveness of
its vehicles in the city + sum over types of aggressiveness x stock (user not traced).

City set-up (`0x922F0`) gives Megapol 5 police hovercars and 5 police cars, and Psyke, Diablo and
Osiron 3 Stormdogs and 1 Valkyrie each. Armed non-X-COM vehicles that arrive home go back into
stock (`0x5F460`/`0x5F5E0`); unarmed traffic is simply removed.

**Confidence/open:** sure. Open: who reads the fleet strength.

**OpenApoc with this change:** `Organisation::purchaseVehicles`, hourly and twice at new game after
the starting fleets. OpenApoc's vehicles are real objects, so a stock is all of an organisation's
vehicles of the type in the city, parked or flying. Its unarmed park (service vehicles,
Transtellar's transport) is still topped up daily for free. The fleet strength is not kept.
**OpenApoc before:** vehicles are real objects topped up daily to a park size with no money spent
(`updateVehicleAgentPark`); no budget, share, list or cap.

## 4. Police replacement `0x10390`

Counters `0x183A70` (police hovercars) and `0x183A6E` (police cars), each raised by 1 (up to 5)
whenever a Megapol vehicle of that type is removed from the city (`0x58040`): destroyed, or an
armed vehicle landing home (`0x5F460`, which also puts it back in stock). About 40 other callers
of `0x58040` were not each checked, so other removals may raise the counter too. New game adds
3 to each and runs the routine once.

Hourly, for each pending hovercar: if Megapol has more than 10 flying vehicles in the city, the
whole hovercar counter is cleared and the loop stops; otherwise, if the stock is not empty, one is
taken from stock (taken even if the launch then fails) and created at a random building of the
whole city (Megapol only needs to own a building), with profile 6. The counter drops by the
number launched; without stock the entries wait. Police cars work the same with Megapol's road
vehicles (more than 10 clears the counter), and each new car is sent to a random building; one
that gets no route is removed again.

**Confidence/open:** sure.

**OpenApoc with this change:** `GameState::updatePoliceReplacement`. A loss counts when a Megapol
police vehicle is destroyed; landing home is not a loss, because OpenApoc keeps parked vehicles as
objects. A relaunched vehicle leaves its own building for a random Megapol building; the original
creates it at a random building of the city. **OpenApoc before:** none.
