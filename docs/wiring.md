# Wiring

Wires are soldered straight from board to board, with no breadboard or header
pins. Mistakes are harder to undo this way, so add one part at a time and test
each before the next. The [build order](#build-order) is below the pin tables.

The numbers are the ones printed on the SparkFun board. Where it also prints a
function, that's in parentheses.

The board has only **one 3V3 pin and one GND pin**, and all three parts share
them. Solder one wire to each, splice the branches onto it, and cover the joints
with heat-shrink. Use 3V3 for power, not VBATT or VUSB.

- 3V3 goes to the DAC and the screen.
- GND goes to the DAC, the screen, COMA, and COMB.

Lay the parts out in their final positions before cutting any wire, and keep
wires under about 10 cm (4 in), especially the screen's.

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

Solder the wheel to its breakout first, before any wires.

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

## Build order

Use USB power only until the last step. Before every bit of soldering, unplug
USB. After it, and before plugging back in, use a multimeter to check that 3V3
and GND are **not** shorted together.

| Step | Do this | What you should see |
|---|---|---|
| 1 | [Load the software](install.md) onto the bare main board | Flashing finishes without errors |
| 2 | Solder the screen | "DAC not found" |
| 3 | Solder the DAC | "No SD card" |
| 4 | Insert a FAT32 card with some MP3s, then tap RESET | The main menu |
| 5 | Solder the wheel to its breakout, then wire the breakout | You can scroll and play a song |
| 6 | Check the battery's polarity, then plug it in | It runs without USB |

If you see something else, stop and fix it before adding the next part. The
messages say to press the center button, but until the wheel is wired, tap RESET
instead. Don't glue anything or close a case until all six steps work.

## Safety

1. **Check the battery plug's polarity** against the + and - marks on the board.
   Not all JST batteries are wired the same way, and a reversed one can destroy
   the board. Swap the pins in the plug if they don't match.
2. Turn the volume down and take the headphones **out of your ears** for the
   first song.

Never puncture, crush, or solder directly to a LiPo cell, and don't leave it
charging unattended while you're still testing.
