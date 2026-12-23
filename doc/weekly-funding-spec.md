# Weekly funding, overheads and the new game

How the original X-COM: Apocalypse pays X-COM, assesses the next week's grant and starts a
campaign. Worked out from the patched GOG city program (`UFO2P.EXE`); CD v1.0 behaves the same.
This describes behaviour only: no original code. Addresses are those of the GOG program.

## The weekly step (`0x946B0`, Monday 00:00)

1. X-COM receives this week's grant F, which the government paid at the last assessment.
2. The organisations' building economy runs.
3. **Assessment** of next week's grant (skipped for good once funding has stopped):
   - S = this week's score, T = the total score before this week.
   - **Stop:** if the government is hostile to X-COM or T < -2400, this week's grant is taken back
     from X-COM's balance, the grant becomes 0 and funding stops for the rest of the campaign.
   - Otherwise the score adjustment A comes from the weekly rating table (the strongest matching
     line): S > 400: +F/20, up to S > 12800: +F/4; S < 0: -F/15, down to S < -1600: -F/4.
   - **Government finances:** with G = government balance / 2, if G <= 0 the new grant is 0 and
     the adjustment shown is 0; otherwise the new grant F + A is cut to G when it is more than G
     ("poor state of government finances").
   - The government pays the new grant from its balance now.
4. Wages and upkeep are charged: each person's wage, plus the weekly cost of each **finished**
   facility. Facilities under construction cost nothing.
5. The weekly funding screen: current income F, then one of the texts (total hostility, abysmal
   performance, pleased / not pleased, government finances), the adjustment A and the income for
   next week (the new grant).
6. The finance screen, also in the weeks after funding has stopped (the funding screen is then
   skipped).

Then, still on Monday, the daily steps run. Their last step moves each score category's week value
into its total and shows the score screen. That happens on every day, after the weekly screens on
Mondays. The score screen's totals column shows the totals before this week.

## Score in OpenApoc

OpenApoc keeps running totals that already include the current week (`totalScore`), and resets
`weekScore` at the end of the weekly step. So the total before this week is `totalScore -
weekScore`: the assessment and the score screen's totals column use that.

## New game (`0xBA360`)

After the city, organisations and first base are set up:

1. Twice, silently: the weekly step's organisation economy and market (no assessment screen, no
   screens at all), and the organisations' vehicle purchases. X-COM's funds are set after this, so
   it is paid nothing.
2. UFO production, once.
3. Funds from the difficulty: balance 140,000 - 10,000 x difficulty, weekly grant 92,000 - 3,000
   x difficulty.
4. Date 2084-03-07 (a Tuesday) 12:00, speed slow.

Then "Welcome to X-COM Apocalypse" is posted to the message log.

## What OpenApoc did instead

- It paid this week's grant capped at half the government's balance, then changed next week's
  grant by the score. The original pays this week's grant in full and caps next week's.
- When funding stopped it paid nothing that week (the same balance as the original's paying and
  taking back), but judged the total score including this week.
- The funding screen recomputed the assessment instead of showing the one made, from the
  government's balance after it had already paid.
- Facilities under construction paid upkeep, also on the finance screen.
- The score screen was skipped on Mondays, and its totals column included the current week.
- A new game ran a whole weekly step: X-COM got an extra week's grant, and the weekly report it
  raised was lost behind the loading screen.
- The welcome went to the ticker only, and a new game started paused.
