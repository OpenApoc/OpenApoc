# Recruits, market and after-battle costs

How the original X-COM: Apocalypse fills the pool of applicants, restocks, prices and announces
the market, charges for battle damage, and frees the Mutant Alliance. Worked out from the patched
GOG city program (`UFO2P.EXE`) and, for the damage count, the battle program (`TACP.EXE`); CD v1.0
behaves the same. This describes behaviour only: no original code. Addresses are those of the GOG
programs. `random(n)` is 0..n inclusive; d is the difficulty, 0..4. Organisation indices: 2
Government to 22 Osiron, 23 S.E.L.F., 24 Mutant Alliance.

## 1. Recruits `0x7A5D0`

Daily. Staff types (record +0x23): 0 agents, 1-3 the three scientist kinds. Applicants are person
records in use with +0x21 (former organisation) != X-COM and the applicant flag +0xB0 set.

1. Leavers: for each type, random(applicants / 3 + 1) of that type leave (the first ones in record
   order).
2. Arrivals: per type, min(random(3), cap - (X-COM staff + applicants of that type)), caps 100
   agents and 50 per scientist kind. Each is created with the type index as agent type and a
   random former organisation 2..22.
3. If the Mutant Alliance's attitude to X-COM is >= 0: min(random(1), 100 - agent total) hybrids
   (agent type 15, organisation 24); if S.E.L.F.'s is >= 0, the same for androids (agent type 14,
   organisation 23). Both count as agents.

**Confidence/open:** sure; the agent-type numbers 14/15 come from the code and the "(Android)"
naming, not from the type table itself.

**OpenApoc with this change:** `GameState::updateApplicants`. The recruit screen now lists every
applicant of the staff types, whatever their organisation. **OpenApoc before**
(`updateHirableAgents`) had a 33 % daily leave chance per applicant, arrivals per organisation
scaled by its relation; different.

## 2. Market

Weekly, inside `0x946B0` for the four tables (vehicle ammo 59, agent equipment 87, vehicle
equipment 49, vehicles 34):

- **Restock** `0x96AB0`: when 0 < week available <= current week: stock = random((min + max) / 2
  + stock) clamped to min..max; the running total +0x12 grows by the change. Then, whenever stock
  > 0 and min = 0 (items without a minimum, e.g. sold alien goods): stock -= stock / 8, and with
  r = random(100): r > 40 -> stock -= stock / 5; r > 70 -> another stock -= stock / 3. Items with
  week 0 are never restocked, only decay.
- **Price** `0x96C10`: week 0: drops by random(2) + 3 % when stock >= max / 2, random(5) + 5 %
  when >= max, random(5) + 10 % when >= 2 max. Otherwise, when min >= 1: mid = (min + max) / 2;
  below mid the price rises by min(3, mid - stock) %, above it falls by min(3, stock - mid) %.
  Always kept within base / 2 .. 2 x base.
- New game (`0x15B50`, at city set-up and again at the end of new-game set-up): price = base,
  stock 0, running total 0, one restock.

**Announcement** `0x96D30` (weekly, after the economy and UFO production): every agent item,
vehicle item and vehicle whose week available equals the new week number and whose maximum stock
is positive (and min <= max; ammunition that belongs to a weapon is skipped) is listed as "name
(manufacturer)". Pages of 18 lines: dialog "Market Announcement" (37.402), "The following items
have come on to the market and can now be purchased, subject to availability:" (37.403), OK.
Shown only when the list is not empty. Vehicle ammunition is never announced.

The 59-record ammunition table (`0x12CC30`, v1.0 file 0x18E2D4, GOG 0x18F0D4): only records 0-14
hold data; 15-58 are all zero. OpenApoc's extractor reads exactly those 15, so nothing is lost.

**Confidence/open:** sure.

**OpenApoc with this change:** `EconomyInfo::update` follows the rules above, the market starts over
at new game, and the announcement is shown. **OpenApoc before** (`EconomyInfo::update`): restock and
pricing exist (not compared rule by rule here); new items are logged, not announced.

## 3. D, the after-battle damage measure

D is field +0xA4 of the scenario block (UFO2P `0x244090`, TACP `0x1ED338`). UFO2P sets it to 0
when writing the scenario (`0xB0B90`); the battle program adds 1 each time a map part (ground,
wall or scenery) is damaged into its next state (`TACP 0x627C0`) and each time a part is removed
(`TACP 0x86CA0`). So **D = number of map parts damaged or destroyed during the battle.**

After the battle (`0xB3FA0`):

- Building battle in the human city (scenario 1, and scenario 4 = X-COM's "Raid building"):
  the building owner pays 50 x D from its funds (quirk: the new balance is kept unless it is
  exactly 0, so balances may go negative). If the owner is not X-COM its attitude to X-COM
  changes with ripple (doc/relations-bribes-spec.md 3) by: D <= 50: 0; 51..250: -(D - 50) / 20 (0..-10); above 250:
  -10 - (D - 250) / 50, at most -50 (from D = 2250). The building's alien status is cleared.
- Base defence won: X-COM pays 50 x D. Lost: the base is lost (`0xB3DE0`).
- Alien-dimension building won: see section 4; no D cost.

**Confidence/open:** sure for UFO2P; the TACP side was read from the two increments only (what
exactly counts as a "part" was not traced further).

**OpenApoc with this change:** OpenApoc counts each `BattleMapPart::die` once the battle has begun,
for alien extermination and X-COM raids on human-city buildings, and for a won base defence. Not
done: the balance quirk and clearing the building's alien status. **OpenApoc before:** no after-
battle cost or relation change from damage.

## 4. Mutant Alliance release

After-battle step `0xB3FA0`, alien dimension, battle won, building function 2 (Food Chamber):
the Mutant Alliance's alien-control flag is cleared; its attitude to X-COM is raised to 100 if
lower and X-COM's to it copied; its attitude to the Aliens drops by 50 with ripple, then is
forced to -100; its infiltration value (`0x1409C8`) is set to 0. Function 7 (Control Chamber)
only sets `0xF3C78` = 1 (no reader found).

**Confidence/open:** sure. Open: the Control Chamber flag's use.

**OpenApoc with this change:** as above; the organisation is also no longer militarized (OpenApoc
marks alien-controlled organisations so). **OpenApoc before:** missing.
