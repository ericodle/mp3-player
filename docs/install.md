# Load the software

Do this first, with only the main board, before you solder anything to it. Then
follow the [build order](wiring.md#build-order) to add the other parts.

## Put the board in download mode

Do this before flashing, whichever method you use:

1. Plug the board into your computer with a USB-C **data** cable.
2. Hold the **BOOT** button.
3. Tap **RESET**, then release **BOOT**.

## Option A: from your browser

Needs desktop Chrome or Edge. Nothing to install.

1. Download `mp3-player-firmware.bin` from the newest entry on the
   [Releases page](https://github.com/ericodle/mp3-player/releases).
2. Open Espressif's [esptool-js](https://espressif.github.io/esptool-js/).
3. Click **Connect** in the Program section and choose the board, which is
   usually called *USB JTAG/serial debug unit*.
4. Set the flash address to **0x0**, choose the file, and start programming.
5. When it finishes, tap **RESET**.

## Option B: from the command line

```sh
pip install esptool
esptool --chip esp32s3 write-flash 0x0 mp3-player-firmware.bin
```

Then tap **RESET**. On Linux, if you get "permission denied", run
`sudo usermod -aG dialout $USER`, then log out and back in.

Both options replace everything on the board, including the saved volume and
position. Your music is on the SD card and isn't touched.

## Option C: build it yourself

You need Docker and nothing else. The first run downloads about 4 GB.

```sh
git clone https://github.com/ericodle/mp3-player.git
cd mp3-player
firmware/build.sh              # build
firmware/package.sh            # make dist/mp3-player-firmware.bin
```

Then flash that file with option A or B. If you have
[ESP-IDF 5.5](https://docs.espressif.com/projects/esp-idf/en/release-v5.5/esp32s3/get-started/)
installed, use it instead, and you can watch the log too:

```sh
cd firmware
idf.py flash monitor
```

## Add music

Format the card as **FAT32** and copy your MP3s to it in any folders you like.
Use a card reader for a big library, since USB copying is slow (1 MB/s at best).

For a few songs, use **Settings > USB drive mode**. The card appears on your
computer as a drive. Eject it when you're done, then press Up on the wheel.

If you edit tags with a card reader, use **Settings > Rescan library** after.
New and deleted files are noticed on their own.

## If something's wrong

| Problem | Try |
|---|---|
| Computer doesn't see the board | Try another cable; many only charge. Then repeat download mode |
| "Audio board not found" | Check every wire to the audio board, especially the unlabeled 3V and GND pads |
| "Can't read the card" | Reformat it as FAT32; exFAT isn't supported |
| Screen is lit but blank | Check SCK, MOSI, CS, and D/C |
| Screen shows speckles or wrong colors | Shorten its wires, or lower `LCD_CLOCK_HZ` in `firmware/main/display.c` |
| Screen is upside down | Swap the `mirror` arguments in `firmware/main/display.c` |
| Wheel goes the wrong way | Set `ENC_DIRECTION` to -1 in `firmware/main/board.h` |
| Two clicks to move one row | Set `ENC_COUNTS_PER_DETENT` to 4 in the same file |
| Some buttons do nothing | Wire both COMA and COMB to GND |
| Menus work but there is no sound | Turn the wheel on the Now Playing screen to raise the volume, then check XDCS |
| Sound skips | Try a faster card. The log prints the decoder's CPU use every 30 s |

Still stuck? Open an issue with the log. To see it, connect with any serial
monitor at 115200 baud.
