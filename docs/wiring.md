# Wiring

Wires are soldered straight from board to board, with no breadboard or header
pins. Mistakes are harder to undo this way, so add one part at a time and test
each before the next. The [build order](#build-order) is below the pin tables.

The numbers are the ones printed on the SparkFun board. Where it also prints a
function, that's in parentheses.

The board has only **one 3V3 pin and one GND pin**, and all three parts share
them. Solder one wire to each, splice the branches onto it, and cover the joints
with heat-shrink. Use 3V3 for power, not VBATT or VUSB.

- 3V3 goes to the audio board and the screen.
- GND goes to the audio board, the screen, COMA, and COMB.

Lay the parts out in their final positions before cutting any wire, and keep
wires under about 10 cm (4 in), especially the screen's.

### Audio board (Music Maker FeatherWing)

| Audio board pad | Board pin |
|---|---|
| 3V | 3V3 |
| GND | GND |
| SCK | 4 |
| MP3CS | 5 |
| XDCS | 6 |
| DREQ | 7 |
| rst | 14 |
| MOSI | 43 (TXO) |
| MISO | 44 (RXI) |
| MIDI | 3V3 |

**The 3V and GND pads aren't labeled.** Hold the board with the headphone jack on
the left and the reset button at the top. Along the bottom edge, counting from the
left, **3V is the 2nd pad and GND is the 4th**. Adafruit has a
[photo with them highlighted](https://learn.adafruit.com/adafruit-music-maker-featherwing/pinouts#power-pins-2575143).

- Most pads come in connected pairs, so you can solder to either one.
- rst is the single pad near the middle, next to the big chip.
- MIDI is an unused input that shouldn't be left floating. A short wire to the
  audio board's own 3V pad is enough. Leave the MIDI solder jumper open.
- The G pads next to the headphone jack are for audio only. Don't use them as GND.
- Leave SD CS unconnected. The music card goes in the main board's slot, not this one.

### Screen (2.0" ST7789)

| Screen pin | Board pin |
|---|---|
| Vin | 3V3 |
| GND | GND |
| SCK | 12 (SCK) |
| MOSI | 11 (PICO) |
| CS | 10 |
| D/C | 13 (POCI) |
| BL | 21 |

Leave RST, MISO, and SDCS unconnected; the screen resets itself. The screen's own SD slot isn't used: the card
goes in the slot on the main board.

### Wheel (ANO encoder on its breakout)

If you bought the wheel and breakout separately, solder them together first.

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

That uses every pin on the board. The log comes out over USB.

## Build order

Use USB power only until the last step. Before every bit of soldering, unplug
USB. After it, and before plugging back in, use a multimeter to check that 3V3
and GND are **not** shorted together.

| Step | Do this | What you should see |
|---|---|---|
| 1 | [Load the software](install.md) onto the bare main board | Flashing finishes without errors |
| 2 | Solder the screen | "Audio board not found" |
| 3 | Solder the audio board | "No SD card" |
| 4 | Insert a FAT32 card with some MP3s, then tap RESET | The main menu |
| 5 | Solder the wheel | You can scroll and play a song |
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
