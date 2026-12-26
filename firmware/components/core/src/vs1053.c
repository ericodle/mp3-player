#include "vs1053.h"
#include "player.h"
#include <string.h>

enum { R_MODE = 0, R_STATUS = 1, R_CLOCKF = 3, R_WRAM = 6, R_WRAMADDR = 7, R_VOL = 11 };
#define MODE_BASE    0x4800             // reset default: native SPI mode
#define MODE_CANCEL  0x0008
#define CLOCK_3_5X   0x8800             // the datasheet's recommended setting
#define END_FILL     0x1E06
#define BLOCK        32                 // most bytes the chip promises to take at once

static const vs1053_io_t *io;
static bool streaming;

// DREQ high means there is room for 32 bytes or one command. The chip buffers
// 2048 bytes (12 ms at 44.1 kHz), so sleeping 2 ms at a time is safe.
static bool wait_ready(void)
{
    for (int ms = 0; !io->dreq(); ms += 2) {
        if (ms > 100) return false;
        io->delay_ms(2);
    }
    return true;
}

static bool reg_write(uint8_t reg, uint16_t v)
{
    if (!wait_ready()) return false;
    uint8_t rx[4];
    io->sci((uint8_t[]){0x02, reg, v >> 8, v & 0xFF}, rx);
    return true;
}

static bool reg_read(uint8_t reg, uint16_t *v)
{
    if (!wait_ready()) return false;
    uint8_t rx[4] = {0};
    io->sci((uint8_t[]){0x03, reg, 0, 0}, rx);
    *v = rx[2] << 8 | rx[3];
    return true;
}

static bool send(const uint8_t *p, int n)
{
    while (n > 0) {
        int k = n < BLOCK ? n : BLOCK;
        if (!wait_ready()) return false;
        io->sdi(p, k);
        p += k;
        n -= k;
    }
    return true;
}

bool vs1053_init(const vs1053_io_t *i)
{
    io = i;
    streaming = false;
    io->reset(true);
    io->delay_ms(5);
    io->reset(false);
    io->delay_ms(5);                    // DREQ stays low about 1.8 ms after reset
    uint16_t status, vol;
    return reg_write(R_CLOCKF, CLOCK_3_5X) && reg_write(R_MODE, MODE_BASE) && reg_write(R_VOL, 0xFEFE) &&
           reg_read(R_STATUS, &status) && (status >> 4 & 15) == 4 &&      // 4 = VS1053
           reg_read(R_VOL, &vol) && vol == 0xFEFE;                        // wiring works both ways
}

// Ends the current stream the way datasheet section 10.5.2 asks.
static bool stop(void)
{
    static const uint8_t zero[BLOCK];
    uint16_t mode = MODE_CANCEL, fill;
    if (!reg_write(R_MODE, MODE_BASE | MODE_CANCEL)) return false;
    for (int sent = 0; mode & MODE_CANCEL; sent += BLOCK) {
        if (sent > 4096 || !send(zero, BLOCK) || !reg_read(R_MODE, &mode)) return false;
    }
    if (!reg_write(R_WRAMADDR, END_FILL) || !reg_read(R_WRAM, &fill)) return false;
    uint8_t b[BLOCK];
    memset(b, fill & 0xFF, sizeof b);
    for (int sent = 0; sent < 2052; sent += BLOCK)
        if (!send(b, BLOCK)) return false;
    streaming = false;
    return true;
}

bool vs1053_start(int rate)
{
    if (rate <= 0 || rate > 48000 || (streaming && !stop())) return false;
    uint32_t bps = rate * 4;
    // A data length of 0xFFFFFFFF means "until canceled" (section 10.6).
    const uint8_t h[44] = {
        'R', 'I', 'F', 'F', 0xFF, 0xFF, 0xFF, 0xFF, 'W', 'A', 'V', 'E',
        'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 2, 0,
        rate & 0xFF, rate >> 8, 0, 0, bps & 0xFF, bps >> 8 & 0xFF, bps >> 16 & 0xFF, 0, 4, 0, 16, 0,
        'd', 'a', 't', 'a', 0xFF, 0xFF, 0xFF, 0xFF,
    };
    streaming = true;
    return send(h, sizeof h);
}

bool vs1053_write(const int16_t *pcm, int frames)
{
    return streaming && send((const uint8_t *)pcm, frames * 4);     // little-endian, like the ESP32
}

bool vs1053_set_volume(int volume)
{
    int att = volume ? (int)(-2 * volume_to_db(volume)) : 0xFE;     // 0.5 dB steps
    return reg_write(R_VOL, att << 8 | att);
}
