# The alien dimension in the city game

How the original X-COM: Apocalypse shares the clock between Mega-Primus and the alien dimension,
moves the dimension gates and switches the view. Worked out from the patched GOG city program
(`UFO2P.EXE`); CD v1.0 behaves the same. This describes behaviour only: no original code.
Addresses are those of the GOG program.

## The day loop

The city program plays each date city by city, the alien dimension first (`0x105D0`):

1. If an X-COM craft is active in the alien dimension, or crossing a gate towards it, the view
   switches there and the clock is set to a random time of the date: hour 0-11, minute 0-59,
   second 0-59.
2. The alien dimension plays until midnight, or until nothing is left going on there: no active
   X-COM craft, UFOs, projectiles, falling wreckage or agents in flight. Then the clock jumps to
   midnight. If no X-COM craft are there, this part is skipped.
3. The date is stepped back by one, so Mega-Primus plays **the same date**, from 00:00 to
   midnight. The view switches back first if needed.
4. The daily steps run, then the next date.

The human city's periodic work (incursion timer, 5-minute, hourly, daily and weekly steps:
detection, takeovers, research, manufacture, repair, infiltration, healing, organisations, the
economy) runs only while Mega-Primus is played. Craft fuel is used in both cities. So the time
spent in the alien dimension is not Mega-Primus's: it plays every date in full, and its economy,
research and incursions lose nothing.

A city's part ends early only for a battle, the return from one, a new game or the end of the
game. A craft crossing a gate in Mega-Primus waits there until the next midnight. After a battle
the program resumes in the city it left, at the same time, without a switch.

## Gates

Mega-Primus's dimension gates move each time an incursion is launched, in the same step that
picks the incursion (`0x70790` moves them). There is no weekly move.

## Switch screens

`0x6E080` shows, full screen, `UFODATA/ENTDIM.PCX` with "Switching to Alien Dimension" when going
to the alien dimension, or `UFODATA/RETDIM.PCX` with "Returning to city" when coming back. The text
is in the small font, centred on x = 320 and y = 461 in a framed strip across the bottom
(y 440-482). The picture fades in, stays while the other city loads, and fades out; there is no
input. Afterwards the game runs at the slowest speed.

## OpenApoc

OpenApoc has a single clock, so `GameState::setCityClock` follows the day loop on each switch: a
random time of the date going in, and back to the date's midnight coming out. The early end keeps
OpenApoc's test (no X-COM craft, no falling UFO, no projectile). The switch screen shows for 1.5
seconds, since OpenApoc's switch has no loading time, without the fades or the framed strip.
