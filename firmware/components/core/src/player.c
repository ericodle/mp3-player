#include "player.h"
#include <stdlib.h>
#include <string.h>

static uint32_t rnd(player_t *p, uint32_t n)
{
    p->rng ^= p->rng << 13; p->rng ^= p->rng >> 17; p->rng ^= p->rng << 5;
    return p->rng % n;
}

static void swap(uint32_t *a, uint32_t *b) { uint32_t t = *a; *a = *b; *b = t; }

static void close_file(player_t *p)
{
    mp3file_close(p->file);
    p->file = NULL;
}

void player_init(player_t *p, const library_t *lib, uint32_t seed)
{
    memset(p, 0, sizeof *p);
    p->lib = lib;
    p->rng = seed ? seed : 1;
    p->volume = VOLUME_MAX / 2;
    p->heard_gen = ~0u;
}

void player_free(player_t *p)
{
    close_file(p);
    free(p->queue);
    p->queue = NULL;
    p->count = 0;
    p->state = PLAYER_STOPPED;
}

// The slot the listener is on, which can trail the decoder by one track.
static uint32_t cur(const player_t *p)
{
    return p->heard_gen == p->gen && p->heard_pos < p->count ? p->heard_pos : p->pos;
}

static bool open_pos(player_t *p)
{
    close_file(p);
    p->file = mp3file_open(lib_str(p->lib, p->lib->tracks[p->queue[p->pos]].path));
    return p->file != NULL;
}

// Moves one slot. Returns false when the queue has ended.
static bool step(player_t *p, int dir, bool wrap)
{
    if (dir > 0 && p->pos + 1 >= p->count) {
        if (!wrap) return false;
        p->pos = 0;
    } else if (dir < 0 && p->pos == 0) {
        if (!wrap) return true;
        p->pos = p->count - 1;
    } else {
        p->pos += dir;
    }
    return true;
}

// Opens the current slot, skipping unreadable files.
static bool open_from(player_t *p, int dir)
{
    for (uint32_t tries = 0; tries < p->count; tries++) {
        if (open_pos(p)) return true;
        uint32_t before = p->pos;
        if (!step(p, dir, p->repeat == REPEAT_ALL) || p->pos == before) break;
    }
    close_file(p);
    p->state = PLAYER_STOPPED;
    return false;
}

static void shuffle_rest(player_t *p)       // current track first, others random
{
    swap(&p->queue[0], &p->queue[p->pos]);
    p->pos = 0;
    for (uint32_t i = p->count - 1; i > 1; i--) swap(&p->queue[i], &p->queue[1 + rnd(p, i)]);
}

bool player_play_list(player_t *p, const uint32_t *tracks, uint32_t n, uint32_t start)
{
    if (!n || start >= n) return false;
    uint32_t *q = malloc(n * sizeof *q);
    if (!q) return false;
    memcpy(q, tracks, n * sizeof *q);
    free(p->queue);
    p->queue = q;
    p->count = n;
    p->pos = start;
    p->gen++;
    if (p->shuffle) shuffle_rest(p);
    p->state = PLAYER_PLAYING;
    return open_from(p, 1);
}

void player_restore(player_t *p, int track, uint32_t ms)
{
    const library_t *l = p->lib;
    for (uint32_t i = 0; i < l->count; i++) {
        if (l->by_title[i] != (uint32_t)track) continue;
        if (player_play_list(p, l->by_title, l->count, i)) {
            if (ms) mp3file_seek_ms(p->file, ms);
            p->state = PLAYER_PAUSED;
        }
        return;
    }
}

void player_toggle(player_t *p)
{
    if (!p->count) return;
    if (p->state == PLAYER_PLAYING) {
        p->state = PLAYER_PAUSED;
    } else if (p->state == PLAYER_PAUSED) {
        p->state = PLAYER_PLAYING;
    } else {                                // finished: start the queue over
        p->pos = 0;
        p->gen++;
        p->state = PLAYER_PLAYING;
        open_from(p, 1);
    }
}

static void jump(player_t *p, int dir)
{
    if (!p->count) return;
    p->pos = cur(p);
    p->gen++;
    // Skipping by hand always leaves the track, even with repeat-one on.
    if (!step(p, dir, p->repeat != REPEAT_OFF)) {
        close_file(p);
        p->state = PLAYER_STOPPED;
        return;
    }
    if (p->state == PLAYER_STOPPED) p->state = PLAYER_PLAYING;
    open_from(p, dir);
}

void player_next(player_t *p) { jump(p, 1); }

void player_prev(player_t *p)
{
    player_status_t s;
    player_get_status(p, &s);
    if (s.pos_ms > 3000 && p->count) {
        p->pos = cur(p);
        p->gen++;
        open_from(p, 1);
    } else {
        jump(p, -1);
    }
}

void player_seek_rel(player_t *p, int32_t ms)
{
    if (!p->count || p->state == PLAYER_STOPPED) return;
    player_status_t s;
    player_get_status(p, &s);
    int64_t t = (int64_t)s.pos_ms + ms;
    if (t < 0) t = 0;
    if (s.dur_ms > 1000 && t > s.dur_ms - 1000) t = s.dur_ms - 1000;
    uint32_t slot = cur(p);
    if (slot != p->pos || !p->file) {       // decoder already moved on
        p->pos = slot;
        if (!open_pos(p)) return;
    }
    p->gen++;
    mp3file_seek_ms(p->file, t);
}

void player_add_volume(player_t *p, int d)
{
    int v = p->volume + d;
    p->volume = v < 0 ? 0 : v > VOLUME_MAX ? VOLUME_MAX : v;
}

void player_set_shuffle(player_t *p, bool on)
{
    p->shuffle = on;
    if (p->count < 2) return;
    uint32_t slot = cur(p);
    bool ahead = slot != p->pos;            // decoder is already in the next track
    uint32_t track = p->queue[slot];
    p->pos = slot;
    if (on) {
        shuffle_rest(p);
    } else {                                // back to library order
        const library_t *l = p->lib;
        uint8_t *in = calloc(l->count, 1);
        if (!in) return;
        for (uint32_t i = 0; i < p->count; i++) in[p->queue[i]] = 1;
        uint32_t n = 0;
        for (uint32_t i = 0; i < l->count; i++) {
            uint32_t t = l->by_album[i];
            if (!in[t]) continue;
            if (t == track) p->pos = n;
            p->queue[n++] = t;
        }
        free(in);
    }
    if (p->heard_gen == p->gen) p->heard_pos = p->pos;
    if (ahead) {                            // rare: resume the heard track cleanly
        uint32_t ms = p->heard_ms;
        p->gen++;
        if (open_pos(p)) mp3file_seek_ms(p->file, ms);
    }
}

void player_cycle_repeat(player_t *p) { p->repeat = (p->repeat + 1) % 3; }

int player_decode(player_t *p, int16_t *pcm, audio_tag_t *tag)
{
    for (uint32_t tries = 0; p->state == PLAYER_PLAYING && tries <= p->count; tries++) {
        if (p->file) {
            uint32_t ms = mp3file_pos_ms(p->file);
            int n = mp3file_read(p->file, pcm);
            if (n) {
                *tag = (audio_tag_t){p->gen, p->pos, ms, mp3file_duration_ms(p->file), mp3file_rate(p->file)};
                return n;
            }
        }
        // End of track: roll straight into the next one, with no gap.
        if (p->repeat != REPEAT_ONE && !step(p, 1, p->repeat == REPEAT_ALL)) {
            close_file(p);
            p->state = PLAYER_STOPPED;
            return 0;
        }
        if (!open_from(p, 1)) return 0;
    }
    return 0;
}

void player_mark_heard(player_t *p, const audio_tag_t *t)
{
    if (t->gen != p->gen) return;
    p->heard_gen = t->gen;
    p->heard_pos = t->queue_pos;
    p->heard_ms = t->pos_ms;
    p->heard_dur = t->dur_ms;
}

void player_get_status(const player_t *p, player_status_t *s)
{
    bool heard = p->heard_gen == p->gen;
    *s = (player_status_t){
        .state = p->state, .track = -1, .queue_pos = cur(p), .queue_count = p->count,
        .shuffle = p->shuffle, .repeat = p->repeat, .volume = p->volume,
    };
    if (!p->count) return;
    s->track = p->queue[s->queue_pos];
    if (heard) {
        s->pos_ms = p->heard_ms;
        s->dur_ms = p->heard_dur;
    } else if (p->file) {
        s->pos_ms = mp3file_pos_ms(p->file);
        s->dur_ms = mp3file_duration_ms(p->file);
    }
}

float volume_to_db(int v) { return (v - VOLUME_MAX) * 1.5f; }
