# The end of the campaign

How the original X-COM: Apocalypse ends a campaign, and the score it reports. Worked out from the
patched GOG city program (`UFO2P.EXE`); CD v1.0 behaves the same. This describes behaviour only:
no original code. Addresses are those of the GOG program.

## Score

Eight categories, each with a week value and a total:

| # | Category | Changed by |
|---|---|---|
| 0 | Tactical missions | The battle's score |
| 1 | Research completed | + the topic's score |
| 2 | Alien incidents | -30 for each infested building detected |
| 3 | UFOs shot down | + the UFO type's value when an X-COM craft destroys it |
| 4 | X-COM craft shot down | - the craft type's value |
| 5 | UFO incursions | - a quarter of the UFO type's value when a UFO leaves the human city through a gate |
| 6 | Damage to city | - the tile's value when X-COM or aliens damage a building |
| 7 | Alien buildings destroyed | + the building function's value after a won alien building battle |

Category 7's values are a table of ten 32-bit numbers in the city program (data address
`0x1304D8`; file offset 1645436 in the CD v1.0 `UFO2P.EXE` the extractor reads), indexed by the
building's function (the function index of `ALBUILD.BLD`, which also indexes the alien crew table):
400, 400, 300, 500, 300, 250, 250, 350, 300, 500. After a won building battle in the alien
dimension, the building's value is added to category 7.

Category 7 counts in the weekly score the Senate assesses and in the score screen's totals, but the
original never shows its row on the score screen (the flag that would is never set). OpenApoc shows
the row, since it changes the totals the player sees. The final score of the end screens is the
week plus total of categories 0-6 only: category 7 is left out.

## Defeat

The check runs at the end of the weekly step, after wages and facility upkeep are charged, and
after every lost base:

1. **Bad debts**: X-COM's balance below -5,000 after the weekly overheads. A balance of exactly
   -5,000 does not end the game, and a negative balance during the week does nothing.
2. **No bases**: none of the base slots is active.

Nothing else ends the campaign: a hostile Senate, stopped funding or a low score only cost income.

The defeat screen (`LOSE.PCX`):

- Title "X-COM IS DEFEATED" in the big font, centred at the top (y = 6).
- The date (for example "Tuesday, 7th March, 2084") at (24, 388), small font.
- "Final Score> " and the score at (24, 406).
- The reason at (24, 424), small font, wrapped at x = 576:
  - bad debts: "Due to bad debts the X-COM organization has been closed down. All operations have
    ceased, bases dismantled and personnel discharged. With no other hope for humanity the Aliens
    will inevitably conquer Earth."
  - no bases: "All X-COM bases have been destroyed. All research data is lost and all personnel
    have left. With no other hope for humanity the Aliens will inevitably conquer Earth."
- It closes on the picture's round OK button (x 602-639, y 443-479), Enter or Escape; other clicks
  do nothing.

Then the lose video `SMK/LOSE1.SMK` plays, and the game returns to the main menu.

In the week of a bad debts defeat, the weekly funding and finance screens come first.

## Victory

After a won building battle in the alien dimension, if the building's function is 9 (the Dimension
Gate Generator), the victory screen follows (`WIN.PCX`): title "THE ALIENS ARE DEFEATED", the date,
the final score and "The Aliens have been defeated. With all Dimension Gates closed and their
homeworld destroyed the Aliens cannot get through to our Dimension. We are victorious.", with the
same layout and closing as the defeat screen. Then the win video `SMK/WINGAME2.SMK` and the main
menu.
