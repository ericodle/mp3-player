// Play queue and decoder. Not thread safe: callers hold one lock around every
// call. Decoding runs ahead of the speaker, so the output side reports what is
// actually being heard through player_mark_heard().
#pragma once
#include "library.h"
#include "mp3file.h"

#define VOLUME_MAX 40

typedef enum { PLAYER_STOPPED, PLAYER_PLAYING, PLAYER_PAUSED } player_state_t;
typedef enum { REPEAT_OFF, REPEAT_ALL, REPEAT_ONE } repeat_t;

typedef struct {
    const library_t *lib;
    mp3file_t *file;
    uint32_t *queue;                   // track indices in play order
    uint32_t count, pos;               // pos: queue slot being decoded
    volatile player_state_t state;
    volatile uint32_t gen;             // bumped on every jump; stale audio is dropped
    bool shuffle;
    repeat_t repeat;
    volatile int volume;               // 0 .. VOLUME_MAX
    uint32_t heard_gen, heard_pos, heard_ms, heard_dur;
    uint32_t rng;
} player_t;

typedef struct {
    player_state_t state;
    int track;                         // library index, -1 if none
    uint32_t pos_ms, dur_ms, queue_pos, queue_count;
    bool shuffle;
    repeat_t repeat;
    int volume;
} player_status_t;

typedef struct { uint32_t gen, queue_pos, pos_ms, dur_ms; int rate; } audio_tag_t;

void player_init(player_t *p, const library_t *lib, uint32_t seed);
void player_free(player_t *p);
bool player_play_list(player_t *p, const uint32_t *tracks, uint32_t n, uint32_t start);
void player_restore(player_t *p, int track, uint32_t ms);          // left paused
void player_toggle(player_t *p);
void player_next(player_t *p);
void player_prev(player_t *p);         // restarts the track if past 3 s
void player_seek_rel(player_t *p, int32_t ms);
void player_add_volume(player_t *p, int delta);
void player_set_shuffle(player_t *p, bool on);
void player_cycle_repeat(player_t *p);
// Decodes the next block (MP3_MAX_FRAMES stereo frames at most); 0 = nothing to do.
int player_decode(player_t *p, int16_t *pcm, audio_tag_t *tag);
void player_mark_heard(player_t *p, const audio_tag_t *tag);
void player_get_status(const player_t *p, player_status_t *s);
float volume_to_db(int volume);        // 0 dB at max, 1.5 dB per step
