# Wiring

The numbers are the ones printed on the SparkFun board. Where it also prints a
function, that's in parentheses.

The board has only **one 3V3 pin and one GND pin**, and all three parts share
them. Run each to a breadboard rail, or join the wires together. Use 3V3 for
power, not VBATT or VUSB.

### Headphone DAC (TLV320DAC3100)

| DAC pin | Board pin |
|---|---|
| VIN | 3V3 |
| GND | GND |
| SCL | 9 (SCL) |
| SDA | 8 (SDA) |
| BCK | 4 |
| WSEL | 5 |
| DIN | 6 |
| RST | 7 |

Leave MCK unconnected: the DAC makes its own clock from BCK.

### Screen (2.0" ST7789)

| Screen pin | Board pin |
|---|---|
| Vin | 3V3 |
| GND | GND |
| SCK | 12 (SCK) |
| MOSI | 11 (PICO) |
| CS | 10 |
| D/C | 13 (POCI) |
| RST | 14 |
| BL | 21 |

Leave MISO and SDCS unconnected. The screen's own SD slot isn't used: the card
goes in the slot on the main board.

### Wheel (ANO encoder on its breakout)

Solder the wheel to its breakout first.

| Wheel pin | Board pin | Purpose |
|---|---|---|
| ENCA | 1 | Turning |
| ENCB | 2 | Turning |
| SW1 | 15 | Center |
| SW2 | 17 | Down |
| SW3 | 42 | Right |
| SW4 | 16 | Up |
| SW5 | 18 | Left |
| COMA | GND | |
| COMB | GND | |

COMA and COMB are **not** joined on the breakout. Wire both, or half the
buttons won't work.

That uses every free pin except 43 (TX) and 44 (RX), which carry debug output.

## Before you power it on

1. With nothing plugged in, use a multimeter to check that 3V3 and GND are
   **not** shorted together.
2. Start with USB power only. Don't connect the battery until everything works.
3. **Check the battery plug's polarity** against the + and - marks on the board.
   Not all JST batteries are wired the same way, and a reversed one can destroy
   the board. Swap the pins in the plug if they don't match.
4. Turn the volume down and take the headphones **out of your ears** for the
   first song.

Never puncture, crush, or solder directly to a LiPo cell, and don't leave it
charging unattended while you're still testing.
