# The aliens' all-out attack

What the original X-COM: Apocalypse does after X-COM wins the Control Chamber, the alien building
of function 7. Worked out from the patched GOG city program (`UFO2P.EXE`). This describes
behaviour only, in our own words. Addresses are those of the GOG program.

## 1. The flag

Winning the battle in the Control Chamber sets a flag (`0xF3C78`, at `0xB409E`). It is saved with
the game. The battle program never sees it.

## 2. The next incursion

The incursion timer is not shortened. When it next comes due, the planner (`0x6D000`) deals the
attack (`0x709D0`) before choosing a wave:

- It deals up to 20 UFOs, one at a time, round robin over the UFO types 1 to 9: Scout,
  Transporter, Fast Attack Ship, Destroyer, Assault Ship, Bomber, Escort, Battleship, Mothership.
  The Probe (type 0) never takes part.
- A type gets one more UFO only while its count stays below the alien dimension's stock of that
  type. The deal stops after 20 rounds, or when no type can take one more.
- With fewer than 10 UFOs dealt, the flag is cleared and a normal wave comes instead.

Otherwise there is no normal wave. The launcher (`0x6D3F0`) sends the UFOs through the gates one
at a time, the lowest type first, each as soon as its gate is clear (`0x6D9C0`). The stock is not
lowered: these UFOs come on top of the alien dimension's fleet. The flag is cleared when the last
one has launched.

## 3. What each UFO does

- It gets the behaviour profile no normal wave uses (profile 9: it looks for targets and fires).
  Half the time (`random(100) > 50`) a Mothership gets the Overspawn drop instead.
- It gets 20 legs (arrivals before it gives up), a waypoint radius of 50 and the city centre as its
  area, and no escort (`0x6DAA0`).
- **Target** (`0x70AD0`): starting from a random building, the first building whose owner the
  aliens are not allied with (their attitude to it below 75), whose owner they have not taken over,
  and which is not destroyed (less than a tenth of its original structure left, `0x70B70`).
- It flies around its target and fires at it, as an ordinary building attack does. When the
  building is destroyed it takes a new target the same way (`0x5A86A`).

So winning the Control Chamber brings the biggest raid of the game, against the buildings of the
organisations the aliens do not hold.

## OpenApoc

**Before:** winning the Control Chamber did nothing.

**With this change:**
- `GameState::alienAllOutAttack` (saved) is set by the Control Chamber win.
- At the next incursion `GameState::allOutAttack` deals the UFOs as above. OpenApoc's stock is the
  UFOs present in the alien city, so the new UFOs are made on top of them and that fleet stays as
  it is.
- They go through the gates like every wave, which OpenApoc already spaces out. Each gets an
  `AttackBuilding` order on a target chosen by `GameState::alienTargetBuilding`.
- Not done, since OpenApoc has no behaviour profiles, legs or Overspawn drop yet:
  - the profile, legs and flight area;
  - the Mothership's Overspawn drop (it attacks too);
  - the new target on destruction (OpenApoc's own rule for ending a building attack applies).
- OpenApoc has no structure value for a building, so "not destroyed" is `Building::isAlive`.

Confidence: high for the flag, the deal, the launch, the clearing and the target rule.
