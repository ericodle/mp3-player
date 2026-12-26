// Streaming MP3 reader: gapless trimming, duration, seeking. Always outputs
// interleaved 16-bit stereo. Portable (POSIX file I/O only).
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define MP3_MAX_FRAMES 1152   // most stereo frames one mp3file_read() returns

typedef struct mp3file mp3file_t;

mp3file_t *mp3file_open(const char *path);
void mp3file_close(mp3file_t *m);
// pcm must hold MP3_MAX_FRAMES * 2 samples. Returns frames written, 0 at end.
int mp3file_read(mp3file_t *m, int16_t *pcm);
bool mp3file_seek_ms(mp3file_t *m, uint32_t ms);
uint32_t mp3file_pos_ms(const mp3file_t *m);
uint32_t mp3file_duration_ms(const mp3file_t *m);
int mp3file_rate(const mp3file_t *m);
