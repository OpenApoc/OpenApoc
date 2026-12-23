# Alien takeover screen

What the original X-COM: Apocalypse shows when the Aliens take over an organisation. Worked out
from the patched GOG city program (`UFO2P.EXE`); CD v1.0 behaves the same. This describes behaviour
only: no original code. Addresses are those of the GOG program.

## 1. Text drawing

`0x27020` draws a string: EAX text, EBX x, ECX y (top of the first line), EDX colour value, one
stack byte = font. Four globals, cleared again after every call, change the layout:

| Global | Meaning |
|---|---|
| `0xD4D12` | wrap limit: a line breaks at a space when x + line width would pass this absolute x |
| `0xD4D14` | centre x: each line is placed at centre - width / 2 (x argument ignored) |
| `0xD4D16` | centre y: the block is centred vertically on this y |
| `0xD4D18` | right edge: each line ends at this x |

After drawing, `0x183ADE` holds the y below the last line (next line position).

| Font | File | Line step | Colour |
|---|---|---|---|
| 0 | `UFODATA/SMALFONT.DAT` + `.SPC` (glyphs 14 x 15) | 14 px | glyph pixel 1..2 looked up in the 3-byte scheme `0xE69F0 + 3 x EDX`; schemes 0 and 1 both give palette indices 1 and 2 |
| 1 | `UFODATA/SMALLSET.DAT` (sprite glyphs, widths at `0xE6925`) | 12 px | the sprite's own colours |
| 2 | `UFODATA/BIGFONT.DAT` + `.SPC` (glyphs 14 x 24) | 28 px | glyph pixel + (EDX - 1) |

These are OpenApoc's `smalfont`, `smallset` and `bigfont`.

The date text (`0x988C0`, arguments weekday, day, month, year) is built as
weekday name (group 36: "Monday".."Sunday") + ", " + ordinal day (group 35: "1st".."31st") +
month (group 26, stored with a leading space and a trailing ", ": " March, ") + the year in decimal,
giving e.g. **"Tuesday, 7th March, 2084"**. Weekday 0 is Monday; the month index is 0-based.

Numbers are plain decimal with a leading "-" when negative, no thousands separators (`0xC0769`).

## 2. The takeover check and screen (`0x6FE10`, INFILT.PCX)

**When**: `0x6FE10` is part of the 5-minute bundle (`0x4A9D0`), human city only (it returns at
once in the alien dimension). Each call checks a single organisation index taken from a rotating
counter (`0xF3DB4`): after the check the counter goes up by 1 and wraps from 61 back to 2. Only
indices 2..26 are organisations (27 and above do nothing), so **each organisation is checked once
every 60 calls = every 5 game hours**. It is not a weekly event.

**Check**: the organisation is not already alien-controlled (byte +0x11 of its record, `0x17FB4C`
table, 0x1B6 bytes each, is 0) and `random(0..100) < infiltration - 100`, where infiltration is the
int32 at `0x13F4C8 + org x 0xE0`. So nothing happens at 100 or below, and the chance per check is
(infiltration - 100) / 101.

**Effects** (before the screen): infiltration set to 200; the alien-controlled flag set;
relations org->X-COM and X-COM->org set to -100, org->Aliens and Aliens->org set to +100; then for
every other organisation that is already alien-controlled, both directions set to +90 (relation
matrix `0x16EC28`, 28 x 28 signed bytes).

**Screen**: palette black, screen cleared, `ufodata/infilt.pcx` loaded, then:

| Text | String | Position | Font |
|---|---|---|---|
| X-COM funds | the X-COM balance as a number | x = 569, y = 10 (next to the "$" of the picture) | 0, colour scheme 0 |
| Title | 22.78 **"ALIEN TAKEOVER"** | y = 6, centred on x = 320 | 2 (big), colour value 0xE6 |
| Date | current date ("Tuesday, 7th March, 2084" form) | x = 28, y = 85 | 0 |
| Organisation | its name from group 9 (index = organisation index, e.g. 9.3 "Megapol") | x = 28, y = 110 | 0 |
| Body | 22.79 (below) | x = 28, y = 150, wrap at x = 568 | 0 |

The organisation name is **its own line**, not inserted into the text. 22.79 reads: "Our
intelligence sources have informed us that the Aliens have taken control of this organization.
This means that they will actively assist the Aliens and oppose the work of X-COM. We will be
forced to stop all trade relations with them and must be cautious when conducting operations
within their buildings. Right and wrong no longer exists for these people, we must do all we can to
protect the city from them. This must not be the end. We will fight on."

**Closing**: the same OK button as the end screens (x 602..639, y 443..479) plus Enter and Escape.
The palette fades in, the loop redraws the right-hand button column when asked, and ends on the
OK click or either key; then palette fade-out, screen cleared, city redrawn.

**Pause**: the screen is modal, so the game is frozen while it is up, but **the speed is not
changed**: play continues at the previous speed afterwards. It is not logged as a message.

**OpenApoc with this change:** `TakeoverScreen` shows the picture and texts above, over the city
view, and closes on OK, Enter or Escape. Play goes on at the same speed. The check and its effects
are unchanged here. **OpenApoc before:** a notification "Aliens have taken over ...".

Confidence: high. Open: whether the Aliens organisation's own +0x11 flag is set (if it is, the
+90 loop overwrites the +100 towards the Aliens).
