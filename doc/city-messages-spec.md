# City messages

How the original X-COM: Apocalypse logs, shows and pauses for city messages, and the vehicle and
agent steps that raise some of them. Worked out from the patched GOG city program (`UFO2P.EXE`);
CD v1.0 behaves the same. This describes behaviour only: no original code. Addresses are those of
the GOG program.

## The log

One routine (`0x2B320`) posts every message: a text, a map tile or a vehicle, and a message type
0-15.

- The log is a ring of 120 lines, saved with the game. Each line has the date and time, the
  tile or vehicle, the city it was posted in, and up to 55 characters of text.
- A longer text is cut after the last space that keeps the line under 55 characters, and each
  piece is a line of its own.
- The ticker shows the lines in turn, and clears the bar 2 seconds after the last one.
- The message history lists the current city's lines, with day and time. A line with a place
  has a button that centres there and pauses.
- "Center on message" centres on the line the ticker is showing, and pauses. A vehicle line
  follows the vehicle to where it is now.

## Toggles and pauses

Types 1-15 have a toggle each, all on by default and kept in the options, not in the save:

1. UFO spotted
2. vehicle lightly damaged
3. vehicle moderately damaged
4. vehicle heavily damaged
5. vehicle destroyed (also out of fuel)
6. vehicle damaged and returning to base
7. weapon out of ammo
8. vehicle low on fuel
9. cargo, transfer or crash recovery arrived at base
10. vehicle repaired
11. vehicle rearmed (also "not enough ammo", see below)
12. not enough ammo to rearm vehicle
13. vehicle refuelled
14. not enough fuel to refuel vehicle
15. unauthorised vehicle detected

A message whose toggle is on freezes the game and shows it with "Always pause to display this
message?". Type 0 never pauses: agents dying or arriving, a lost base, "Agent(s) rearmed" and the
rest.

The original posts "Not enough ammo to rearm vehicle" with type 11, so toggle 12 does nothing.
OpenApoc keeps that message on its own toggle 12.

"An illegal flyer has been detected." also drops ultra speed to the next speed down.

## Messages and their texts

| Text | When |
|---|---|
| Vehicle lightly / moderately / heavily damaged: v | An X-COM craft hit but not destroyed. One message per hit, for the most severe band it crosses: below its maximum health - 1, below half, below a quarter |
| v destroyed by s / Vehicle destroyed: v | A vehicle destroyed by a shooter / by one that is gone |
| v: Weapon out of ammo: w | An X-COM craft's weapon runs dry |
| Vehicle low on fuel: v | See below |
| Vehicle out of fuel: v | The fuel runs out: the craft explodes (type 5) |
| Cargo arrived: b&nbsp;&nbsp;Supplier: o | Cargo at a base (two spaces before "Supplier") |
| Vehicle Repaired: v | A docked craft back to full health |
| v: Vehicle rearmed / v: Not enough ammo to rearm vehicle | At base, every 5 minutes |
| v: Vehicle refuelled / v: Not enough fuel to refuel vehicle | At base, every 5 minutes |
| Building under attack: b&nbsp;&nbsp;Attacked by: o | A hostile hit, in Mega-Primus only |
| Organization attacked / raided / stormed: b&nbsp;&nbsp;... by: o | Organisation events |
| X-COM Base destroyed due to collapsing building. / X-COM base destroyed by hostile forces. | A base lost (no base name) |
| Unit killed: a | An X-COM agent lost |
| Agent(s) rearmed: b | See below |

## Fuel

Every 5 minutes, each X-COM craft flying in the current city burns one step of fuel. When one step
or less is left, it is ordered home. It also says "Vehicle low on fuel", unless it was already
heading home. When the fuel runs out, the craft is lost.

A docked craft with one step of fuel or less refuses an order to leave, with the same message.

OpenApoc's fuel units each last a little under 5 minutes of flight, so one step is one unit.

## Agent rearm

Every 5 minutes, X-COM agents at a base top up each clip and loaded weapon that is not full. The
clip's rounds go back to the base's stores, and it takes as many as it holds from them. There is
one "Agent(s) rearmed" line per base where a clip took rounds.

## Live alien spotted

After the alien alert screen, the game runs at slow speed if units were sent, and stays paused
otherwise.

## What OpenApoc did instead

- The log kept 50 lines with no city, and did not split long texts.
- The history listed every city's lines, and its buttons centred without pausing.
- "Center on message" used the newest line, not the ticker's.
- Agent died, agent arrived and base destroyed paused by default.
- Out of fuel never paused.
- No speed drop for illegal flyers.
- The damage messages were never raised.
- Low fuel came one unit earlier, did not send the craft home, and had no launch check.
- Agents never rearmed at base, so "Agent(s) rearmed" was never raised.
- The texts had other separators and word order, no weapon name, and the base name in the lost
  base lines.
- After the alien alert, the game ran at slow speed whatever the player chose.
