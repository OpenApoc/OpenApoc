# Damage to battle units: behaviour of the original game

Reverse-engineered behaviour notes, written from analysis of the original executables. They contain
no original code, decompiler output or disassembly; the raw analysis artifacts stay in the private
reverse-engineering workspace and must not be copied into OpenApoc.

## Source

- Analysed in the patched GOG build (`TACP.EXE` SHA-1 `48ef00969d8880a0a152de1b652853fa7ac27393`),
  2026-12-03. Addresses are GOG addresses unless marked v1.0.
- Checked against CD v1.0 (`TACP.EXE` SHA-1 `af32ccc371c153c514fb8e3cc80e765de380aef9`): the
  damage routine's v1.0 twin (`0x5F860`, called from `0x5F72C`) has the same steps, tables and
  constants.
- Prompted by play on 2026-12-03: a brainsucked soldier in Megapol armour could not be hurt by the
  squad's Megapol laser sniper guns and M4000, so the first mission could not be finished.

## Where it happens

- A projectile hitting a unit (`0x5F130`, v1.0 `0x5F72C`) rolls the damage as
  `power / 2 + random(power)`, i.e. 50% to 150% of the ammo's damage, the same as OpenApoc's
  `randDamage050150`. Damage types of one class (class 5 in the payload record) go to a separate
  routine (`0x5FEA0`, not analysed); a few special types (0x1E..0x22) are handled apart. Everything
  else goes to the damage routine below with the body part hit, then to the AI's damage tallies
  (`0x95880`).
- The damage routine (`0x5F240`, v1.0 `0x5F860`) is also called from explosions and other effects
  (`0x7AFB0`, `0x7B090`, `0x7C9C0`, `0x84400`, `0x84C30`; not analysed one by one).

## The damage routine (confidence: high)

In order, for a hit of D points of damage type T on body part P:

1. A unit with no health left is not affected.
2. **Shield.** When the unit has shield points S and type T is one that shields stop (a per-type
   flag): D = D x shield modifier for T / 100. If D < S, the shield loses D points and the hit
   stops here. Otherwise the shield drops to 0 and the **whole** D carries on: the shield's
   remaining points are not taken off the hit (the code zeroes the shield before subtracting it;
   checked in the disassembly).
3. **Worn armour** (units whose kind has body-part armour slots: the kind byte at unit +0x45 is 0).
   The armour item on part P has a current armour value A (kept in the item record at +0x0E; it
   only goes down. Its starting value was not traced; OpenApoc's extractor starts it at the armour
   type's rating):
   - no armour item on P: D = D x the unit's own damage modifier for T / 100;
   - otherwise D' = D x the armour's damage modifier for T / 100, then
     - the armour loses `D' x 3 / A` points (integer division), on **every** hit, whether or not
       the hit gets through; when that loss is A or more the armour item is destroyed;
     - if D' <= A (A as it was before this hit) the hit does no damage;
     - otherwise D = (D' - A) x the unit's own damage modifier for T / 100.
4. **Natural armour** (other kinds): the unit holds a natural armour value N per body part.
   - N = 0: D = D x own modifier / 100;
   - otherwise D' = D x own modifier / 100; N loses `D' x 3 / N` points (to 0 when the loss is N or
     more); D = D' - N when D' > N, else 0.
5. For unit kinds below 2 (byte +0x45) hit on parts 0, 2 or 3, D is capped at max health / 3.
   Which of OpenApoc's body parts these numbers are is not mapped.
6. A hit over max health / 8 makes a random roll that can set a flag for the hit (likely a fatal
   wound; not analysed), unless a per-part flag on the unit (+0x52 + part) is set.
7. D at or above the remaining health brings the unit down (`0x60080`, not analysed); otherwise D
   is taken off health and added to a damage total on the unit (+0x40). The player's units report
   being wounded when their health falls below 2/3 or 1/3 of max health (confidence: medium).

### Worked example: the first mission

Megapol laser pod: damage 26, so a roll of 13..39. Megapol armour: body 45, helmet 44, legs 42,
arms 38, damage modifier 100% for laser. The first hits on the body, helmet and legs do nothing
to the soldier, but each takes 0..2 points off that piece of armour (`D' x 3 / A`, with integer
division about 1.3 on average at 45). On the arms a top roll of 39 already gets 1 point through
and takes 3 points off the armour. The loss per hit grows as the armour wears, so after a few
hits per part rolls start getting through, and repeated fire kills an armoured soldier. M4000 AP
rounds (damage 21, roll 10..31) work the same way, more slowly.

## Comparison with OpenApoc (`BattleUnit::applyDamage`)

- **Fixed 2026-12-03 (armour wear).** OpenApoc took the armour value off the modified damage and
  returned when nothing got through, so armour only wore down on hits that penetrated, by
  `damage / 10 + 1`. A soldier in full Megapol armour was immune to the Megapol laser sniper gun
  and the M4000 forever, apart from the laser's top roll on the arms (1 point, which also wore the
  arm armour). Now worn armour loses `D' x 3 / A` on every hit (types that `dealsArmorDamage()`),
  is destroyed when that loss reaches A, and the hit is checked against A as it was before the hit.
- **Own modifier after armour** (not fixed): OpenApoc does not apply the unit's own damage modifier
  to what gets through worn armour. For human agent types this is likely 100% (not checked).
- **Natural armour does not wear** in OpenApoc (it is the agent type's value, `AgentType::armor`);
  the original keeps a per-unit value that wears as in step 4. Making it wear
  needs a saved per-unit value. Humans have natural armour 0, so this only matters for aliens.
- **Shield collapse** (not fixed): OpenApoc's shield takes the whole hit and the hit stops even when
  the shield is destroyed; in the original the whole hit carries on when it is at least the
  shield's remaining points.
- **Max health / 3 cap** (step 5): not in OpenApoc.
- **Which damage types wear armour**: OpenApoc says all but stun, smoke, fire and psionic. The
  original's damage type numbers have not been mapped to OpenApoc's, so whether it matches is open.

## Open questions

1. The separate routine for damage class 5 (`0x5FEA0`) and the special types 0x1E..0x22.
2. The unit kind byte (+0x45) values and the body part numbering (steps 3 to 5).
3. What the roll in step 6 sets.
4. The per-type shield flag (`0x1B25FC`) and which types it lets through.
