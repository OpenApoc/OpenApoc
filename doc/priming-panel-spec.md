# The explosive priming panel

How the original game's battle priming panel works (border `TACBORD3.DAT` in real time,
`TACBORD7.DAT` in turn-based play), compared with OpenApoc's. Worked out from the final
(GOG) release of the original's battle executable; addresses are in that build.

## In the original

A left click on an explosive held in a hand (the grenades, the Proximity Mine, High
Explosive, Boomeroid and Vortex Mine) opens the panel; a right click throws it at once. The
panel (`0x591F0`) has two sliders, 112 pixels wide:

- **Delay.** In real time it runs from 1 to 30, each step a quarter of a second; the text is
  "Delay = " with the seconds, for example "Delay = 1.25s.". There is no "now" in real time.
  In turn-based play it runs from 1 to 6: 1 is "Activates now.", 2 "Activates at end of
  turn.", higher values "Turns before activation: " and the value minus 2. The slider keeps
  its last value between uses.
- **Range.** Shown only for the two explosives with a trigger range, the Proximity Mine and
  the Boomeroid. It runs from 1 to the explosive's damage divided by its explosion falloff
  (75 / 9 = 8 steps for the mine, 70 / 9 = 7 for the Boomeroid), and is set to half of that
  each time the panel opens. The text is "Range = " with the value times 1.5 metres.

The tick primes the explosive; the cross, or selecting another unit, cancels.

## What OpenApoc did differently

- The real-time delay opened at 0, showing "Activates now.", which the original offers
  only in turn-based play; the real-time text lacked its closing full stop.
- The range slider ran from 0 to 6 for every explosive and kept its last value; the text and
  the primed range were one step more than the slider value ((value + 1) x 1.5 m).
- The test meant to prime a range explosive at once only when it has no range was always true
  (`!= Boomeroid || != Proximity`), so a Proximity Mine set to activate at once in turn-based
  play was primed as a contact explosive: it went off where it landed instead of waiting for
  a unit to come in range.

All three now follow the original, with one OpenApoc extra kept: in real time the delay
slider still goes down to "Activates now.", so a unit can set off a charge it carries at once,
but it opens at the original's quarter of a second. Not compared: the turn-based count of
part-turns before an explosive activates.
