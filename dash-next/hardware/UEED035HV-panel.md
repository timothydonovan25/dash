# The panel on the connected board: VIEWE UEED035HV (Sitronix ST7365)

Transflective, 320×480, same 40-pin connector as the ILI9488 panel. The firmware now on the board
detects this panel, so support for it is required, not optional.

- **WR and DC are swapped** against the ILI9488 panel: here WR = GPIO51 and DC = GPIO52.
- Detection that is known to work: after sending TEON (35h) with one wiring, only the right wiring makes TE
  (GPIO49) pulse within ~3 frames. If neither answers, guess and still show a picture.
- The write cycle is "TBD" in the data sheet. 10 MHz is the only speed used so far. Raise it in steps on the bench.
- Orientation with row/column swap (MADCTL MV) on: one mirror, not two. The ILI9488 panel needs both mirrors.
- `UEED035HV.pdf` has no register table. The manufacturer's start-up values, in order (command: data, wait):

11: – , 120 ms | F0: C3 | F0: 96 | 3A: 55 | B4: 01 | B7: C6 | C0: 80 04 | C1: 13 | C5: A7 | C5: 16 |
E8: 40 8A 00 00 29 19 A5 33 | E0: F0 19 20 10 11 0A 46 44 57 09 1A 1B 2A 2D |
E1: F0 12 1A 0A 0C 18 45 44 56 3F 15 11 24 26 | F0: 3C | F0: 69 | 21: – | 29: – , 50 ms
