// VS1053B audio chip, used as a PCM player: it is sent an endless WAV stream,
// so decoding and gapless joins stay in our hands. No ESP32 code in here; the
// pins are reached through vs1053_io_t, which lets the tests use a fake chip.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    void (*sci)(const uint8_t *tx, uint8_t *rx);    // 4-byte command transfer, XCS low
    void (*sdi)(const uint8_t *data, int len);      // up to 32 data bytes, XDCS low
    bool (*dreq)(void);
    void (*reset)(bool active);
    void (*delay_ms)(int ms);
} vs1053_io_t;

// Clock limits after vs1053_init() sets the chip to 43 MHz; commands are also
// sent before that, at 12.288 MHz, so they must stay slow.
#define VS1053_SCI_HZ 1500000
#define VS1053_SDI_HZ 8000000

bool vs1053_init(const vs1053_io_t *io);            // false if no VS1053 answers; muted
bool vs1053_start(int rate);                        // begins 16-bit stereo, any rate to 48 kHz
bool vs1053_write(const int16_t *pcm, int frames);  // blocks until accepted
bool vs1053_set_volume(int volume);                 // 0 .. VOLUME_MAX, 0 is silent
