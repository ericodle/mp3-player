# mp3-player

A pocket MP3 player you can build yourself: an ESP32-S3, a headphone audio board,
a 2-inch color screen, and an iPod-style click wheel. Every part is a
ready-made board, so it's soldering and wiring, with no custom PCB.

![Menu, song list, and now-playing screens](docs/images/screens.png)

> **Status: prototype, not yet tested on real hardware.** The firmware builds,
> and its decoder, library, player, and screens are tested on a PC. The drivers
> for the audio board, screen, wheel, SD card, and battery come from the datasheets and
> have not run on a finished player yet. If you build one, please open an issue
> and say how it went.

## What it does

- Plays MP3s from a microSD card, with no gap between tracks
- Browses by song, artist, and album, using your files' tags
- English only: accents are dropped (Beyoncé shows as Beyonce), and titles in
  other alphabets fall back to the file name
- Shuffle, repeat, seeking, and resuming where you left off
- Works as a USB drive for copying music
- Charges over USB-C, shows the battery level, and sleeps when idle

It doesn't do Bluetooth, album art, playlists, or formats other than MP3.

## Make one

1. **[Buy the parts](docs/parts.md)**: about US$80, plus a battery and SD card.
2. **[Load the software](docs/install.md)** onto the main board: from a browser, with
   nothing to install, or build it yourself.
3. **[Solder it together](docs/wiring.md)**: 26 connections, one part at a time, with a
   test after each. No breadboard needed.

## Try it without any hardware

The simulator runs the same player and screens in a window on Linux:

```sh
sudo apt install build-essential cmake git libx11-dev alsa-utils
sim/get_lvgl.sh
cmake -S sim -B sim/build && cmake --build sim/build -j4
sim/build/sim ~/Music
```

It saves a small index in `~/Music/.mp3player`, as the player does on its card.

## Controls

| Wheel | In menus | While playing |
|---|---|---|
| Turn | Move | Volume |
| Center | Select | Play / pause |
| Up | Back | Back to the menu |
| Down | Play / pause | Play / pause |
| Left / right | Previous / next track | Previous / next track |
| Hold left / right | Rewind / fast-forward | Rewind / fast-forward |
| Hold down | Sleep | Sleep |

Press the center button to wake it. When the screen has gone dark, the first
touch only lights it up, except for play, previous, and next.

## How it's organized

| Folder | Contents |
|---|---|
| `firmware/components/core` | Decoder, tags, library, player, and screens. Plain C, no hardware |
| `firmware/main` | ESP32-S3 drivers and startup. Pins are in `board.h` |
| `sim` | Desktop simulator |
| `tests` | Tests for the core. Run them with `tests/run.sh` |

## License

The code is [MIT](LICENSE). It includes
[minimp3](https://github.com/lieff/minimp3) (CC0) and
builds against [LVGL](https://lvgl.io) (MIT) and
[ESP-IDF](https://github.com/espressif/esp-idf) (Apache 2.0).
