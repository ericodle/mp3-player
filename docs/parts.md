# Parts

Everything is available from DigiKey. Prices are in US dollars, seen in
December 2026; check them before ordering.

| Part | DigiKey no. | Price |
|---|---|---|
| [SparkFun Thing Plus ESP32-S3](https://www.digikey.com/en/products/detail/sparkfun-electronics/24408/22606864) (WRL-24408) | 1568-24408-ND | $28.06 |
| [Adafruit TLV320DAC3100 breakout](https://www.digikey.com/en/products/detail/adafruit-industries-llc/6309/26552626) (6309) | 1528-6309-ND | $6.95 |
| [Adafruit 2.0" 320x240 IPS screen, ST7789](https://www.digikey.com/en/products/detail/adafruit-industries-llc/4311/10313914) (4311) | 1528-4311-ND | $19.95 |
| [Adafruit ANO scroll wheel](https://www.digikey.com/en/products/detail/adafruit-industries-llc/5001/15277532) (5001) | 1528-5001-ND | $8.95 |
| [Breakout board for the wheel](https://www.digikey.com/en/products/detail/adafruit-industries-llc/5221/15277534) (5221) | 1528-5221-ND | $1.50-4.95 |

You also need:

- **A single-cell 3.7 V LiPo battery**, protected, about 1000-1200 mAh, with a
  2-pin JST-PH plug. DigiKey's ([1528-1838-ND](https://www.digikey.com/en/products/detail/adafruit-industries-llc/258/5054544))
  ships by ground only, so outside North America, buy one locally.
- **A microSD card**, formatted as FAT32. Cards over 32 GB usually come as
  exFAT, which won't work until you reformat them.
- **A USB-C cable that carries data**, not a charge-only one.
- **Wired headphones** with a 3.5 mm plug.

For soldering it together:

- Soldering iron, thin solder (0.6-0.8 mm), and flux
- Stranded silicone wire, 28 or 30 AWG, in several colors
- Heat-shrink tubing and Kapton tape, to keep the boards from shorting together
- Desoldering braid, for fixing mistakes
- A multimeter

You don't need header pins or a breadboard: wires are soldered straight to the
boards.

## Why these parts

- **Main board:** already has the SD slot, battery charger, and fuel gauge.
- **DAC:** has a headphone amplifier and jack, so nothing else is needed for sound.
- **ESP32-S3:** can act as a USB drive. It has no Bluetooth audio.

Using a different ESP32-S3 board means changing the pins in
[`board.h`](../firmware/main/board.h), and the flash and PSRAM settings in
[`sdkconfig.defaults`](../firmware/sdkconfig.defaults).
