#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "buttons.h"
#include "id3.h"
#include "library.h"
#include "player.h"
#include "vs1053.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static char dir[400];
static int16_t pcm[MP3_MAX_FRAMES * 2];
static const char *P(const char *rel) { static char b[600]; snprintf(b, sizeof b, "%s/%s", dir, rel); return b; }

static void test_decode(const char *mp3, const char *raw, long want, int rate)
{
    mp3file_t *m = mp3file_open(P(mp3));
    CHECK(m);
    if (!m) return;
    CHECK(mp3file_rate(m) == rate);
    FILE *r = raw ? fopen(P(raw), "rb") : NULL;
    long total = 0;
    double err = 0;
    int16_t ref[MP3_MAX_FRAMES * 2];
    for (int n; (n = mp3file_read(m, pcm));) {
        if (r && fread(ref, 4, n, r) == (size_t)n)
            for (int i = 0; i < 2 * n; i++) err += pow(pcm[i] - ref[i], 2);
        total += n;
    }
    double rms = sqrt(err / (2.0 * total));
    printf("  %-22s %ld samples, want %ld, RMS error vs ffmpeg %.2f\n", mp3, total, want, r ? rms : -1);
    CHECK(total == want);
    if (r) { CHECK(rms < 2.0); fclose(r); }
    CHECK(labs((long)mp3file_duration_ms(m) - want * 1000 / rate) <= 1);
    mp3file_close(m);
}

static void test_seek(const char *mp3)
{
    mp3file_t *m = mp3file_open(P(mp3));
    CHECK(m);
    if (!m) return;
    CHECK(mp3file_seek_ms(m, 3000));
    CHECK(mp3file_pos_ms(m) == 3000);
    long n, left = 0;
    while ((n = mp3file_read(m, pcm))) left += n;
    double want = (mp3file_duration_ms(m) - 3000) / 1000.0, got = (double)left / mp3file_rate(m);
    printf("  %-22s after seek: %.2f s left, want %.2f\n", mp3, got, want);
    CHECK(fabs(got - want) < 0.2);
    mp3file_close(m);
}

// Damaged files must be refused, not played as noise. Fixed seed: a failure repeats.
static void test_junk(void)
{
    static uint8_t b[60000];
    uint32_t x = 2463534242u;
    int opened = 0;
    for (int k = 0; k < 400; k++) {
        for (size_t i = 0; i < sizeof b; i++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; b[i] = x >> 24; }
        FILE *f = fopen(P("ref/junk.mp3"), "wb");
        CHECK(f);
        if (!f) return;
        fwrite(b, 1, sizeof b, f);
        fclose(f);
        mp3file_t *m = mp3file_open(P("ref/junk.mp3"));
        opened += m != NULL;
        mp3file_close(m);
    }
    remove(P("ref/junk.mp3"));
    printf("  400 junk files: %d mistaken for music\n", opened);
    CHECK(opened == 0);
}

static const track_t *by_title(const library_t *l, const char *t)
{
    for (uint32_t i = 0; i < l->count; i++)
        if (!strcmp(lib_str(l, l->tracks[i].title), t)) return &l->tracks[i];
    return NULL;
}

static int progress_calls;
static void progress(uint32_t n, void *c) { (void)n; (void)c; progress_calls++; }

static void test_library(library_t *l)
{
    CHECK(library_load(l, dir, true, progress, NULL));
    CHECK(progress_calls > 0);
    CHECK(l->count == 10);                 // "._01.mp3" is ignored
    CHECK(by_title(l, "Senorita Cafe"));    // UTF-16 tag, accents dropped
    CHECK(by_title(l, "moon"));             // tag has no Latin letters: use the file name
    CHECK(by_title(l, "No Tags Here"));     // from the file name
    CHECK(by_title(l, "With Art"));
    int hits = 0;
    for (uint32_t i = 0; i < l->album_count; i++) {
        const char *n = lib_str(l, l->albums[i].name);
        if (!strcmp(n, "Greatest Hits")) { hits++; CHECK(l->albums[i].count == 1); }
        if (!strcmp(n, "First") && l->albums[i].count >= 3) {
            const uint32_t *t = l->by_album + l->albums[i].start;
            CHECK(l->tracks[t[0]].track == 1 && l->tracks[t[1]].track == 2 && l->tracks[t[2]].track == 10);
        }
    }
    CHECK(hits == 2);                      // same album name, different folders
    // The second load must come from the cache and match.
    library_t c;
    progress_calls = 0;
    CHECK(library_load(&c, dir, false, progress, NULL));
    CHECK(progress_calls == 0);
    CHECK(c.count == l->count && c.album_count == l->album_count);
    CHECK(by_title(&c, "moon"));
    library_free(&c);
    // A new file must invalidate it; a corrupt cache must be ignored.
    char cmd[1300];
    snprintf(cmd, sizeof cmd, "cp '%s/Beta/moon.mp3' '%s/Beta/new.mp3'", dir, dir);
    CHECK(!system(cmd));
    CHECK(library_load(&c, dir, false, progress, NULL) && c.count == 11 && progress_calls > 0);
    library_free(&c);
    remove(P("Beta/new.mp3"));
    CHECK(library_load(&c, dir, false, progress, NULL) && c.count == 10);
    library_free(&c);
    FILE *f = fopen(P(".mp3player/library.bin"), "r+b");
    CHECK(f);
    if (f) { fseek(f, 20, SEEK_SET); for (int i = 0; i < 200; i++) fputc(0xEE, f); fclose(f); }
    CHECK(library_load(&c, dir, false, progress, NULL) && c.count == 10 && by_title(&c, "With Art"));
    library_free(&c);
}

static long drain(player_t *p, int max_blocks)
{
    long total = 0;
    audio_tag_t t;
    for (int n; max_blocks-- > 0 && (n = player_decode(p, pcm, &t));) { player_mark_heard(p, &t); total += n; }
    return total;
}

static const char *cur_title(player_t *p)
{
    player_status_t s;
    player_get_status(p, &s);
    return s.track < 0 ? "" : lib_str(p->lib, p->lib->tracks[s.track].title);
}

static void test_player(library_t *l)
{
    player_t p;
    player_status_t s;
    audio_tag_t t;
    player_init(&p, l, 7);
    player_toggle(&p); player_next(&p); player_prev(&p); player_seek_rel(&p, 5000);   // empty queue
    CHECK(player_decode(&p, pcm, &t) == 0);

    uint32_t q[3] = {library_find_path(l, P("Alpha/First/01.mp3")), library_find_path(l, P("Alpha/First/02.mp3")),
                     library_find_path(l, P("Alpha/First/10.mp3"))};
    CHECK(player_play_list(&p, q, 3, 0));
    CHECK(drain(&p, 1 << 20) == (6 + 5 + 4) * 44100L);           // gapless album
    CHECK(p.state == PLAYER_STOPPED);
    player_toggle(&p);                                           // play again
    CHECK(p.state == PLAYER_PLAYING && !strcmp(cur_title(&p), "Opening"));

    player_next(&p);
    CHECK(!strcmp(cur_title(&p), "Middle"));
    player_prev(&p);
    CHECK(!strcmp(cur_title(&p), "Opening"));
    drain(&p, 150);                                              // about 3.9 s in
    player_prev(&p);
    player_get_status(&p, &s);
    CHECK(!strcmp(cur_title(&p), "Opening") && s.pos_ms == 0);

    player_toggle(&p);
    CHECK(player_decode(&p, pcm, &t) == 0 && p.state == PLAYER_PAUSED);
    player_seek_rel(&p, 5000);
    player_get_status(&p, &s);
    CHECK(s.pos_ms == 5000 && p.state == PLAYER_PAUSED);
    player_seek_rel(&p, -60000);
    player_get_status(&p, &s);
    CHECK(s.pos_ms == 0);
    player_toggle(&p);

    // Decoder is already in track 2 while track 1 is still being heard.
    player_play_list(&p, q, 3, 0);
    audio_tag_t last = {0};
    while (player_decode(&p, pcm, &t) && t.queue_pos == 0) last = t;
    player_mark_heard(&p, &last);
    CHECK(!strcmp(cur_title(&p), "Opening"));
    player_next(&p);
    CHECK(!strcmp(cur_title(&p), "Middle"));
    CHECK(last.gen != p.gen);                                    // buffered audio is stale

    player_play_list(&p, q, 3, 1);
    p.repeat = REPEAT_ONE;
    drain(&p, 400);
    CHECK(!strcmp(cur_title(&p), "Middle"));
    player_next(&p);
    CHECK(!strcmp(cur_title(&p), "Senorita Cafe"));
    p.repeat = REPEAT_ALL;
    player_next(&p);
    CHECK(!strcmp(cur_title(&p), "Opening"));
    p.repeat = REPEAT_OFF;

    // Whole library, with unreadable files in it: every good track plays once.
    player_play_list(&p, l->by_title, l->count, 0);
    long all = drain(&p, 1 << 20);
    CHECK(p.state == PLAYER_STOPPED && all > 0);

    player_play_list(&p, l->by_title, l->count, 4);
    char now[200];
    strcpy(now, cur_title(&p));
    player_set_shuffle(&p, true);
    CHECK(!strcmp(cur_title(&p), now));
    uint8_t seen[32] = {0};
    for (uint32_t i = 0; i < p.count; i++) seen[p.queue[i]]++;
    for (uint32_t i = 0; i < p.count; i++) CHECK(seen[i] == 1);
    player_set_shuffle(&p, false);
    CHECK(!strcmp(cur_title(&p), now));

    uint32_t bad = 0;
    for (uint32_t i = 0; i < l->count; i++) if (strstr(lib_str(l, l->tracks[i].path), "garbage")) bad = i;
    player_play_list(&p, &bad, 1, 0);
    p.repeat = REPEAT_ALL;
    CHECK(player_decode(&p, pcm, &t) == 0 && p.state == PLAYER_STOPPED);     // no endless loop

    player_restore(&p, q[1], 2000);
    player_get_status(&p, &s);
    CHECK(p.state == PLAYER_PAUSED && s.pos_ms == 2000 && !strcmp(cur_title(&p), "Middle"));
    player_add_volume(&p, 999); CHECK(p.volume == VOLUME_MAX && volume_to_db(p.volume) == 0);
    player_add_volume(&p, -999); CHECK(p.volume == 0);
    player_free(&p);
}

static void test_ascii(void)
{
    static const char *const t[][2] = {
        {"Beyoncé", "Beyonce"}, {"Björk – Jóga", "Bjork - Joga"}, {"Don’t Stop…", "Don't Stop..."},
        {"Straße Æon Œuvre", "Strasse AEon OEuvre"}, {"Łódź Žižek Ÿ ſ", "Lodz Zizek Y s"},
        {"Ñandú ŉ Ŋŋ Őő Ŕ ĸ ĳ", "Nandu n Nn Oo R k ij"}, {"What?? ok", "What?? ok"}, {"愛 Love 愛人", "? Love ?"},
    };
    for (size_t i = 0; i < sizeof t / sizeof *t; i++) {
        char b[64];
        strcpy(b, t[i][0]);
        bool ok = text_to_ascii(b);
        if (strcmp(b, t[i][1])) printf("  got \"%s\", want \"%s\"\n", b, t[i][1]);
        CHECK(ok && !strcmp(b, t[i][1]));
    }
    char none[] = "月亮", cut[] = "a\xE6\x9C";
    CHECK(!text_to_ascii(none));
    CHECK(text_to_ascii(cut));               // cut-off character must not overrun
}

static void test_buttons(void)
{
    button_t b = {0};
    int clicks = 0, holds = 0, reps = 0;
    #define RUN(level, from, to) for (uint32_t t = from; t < to; t += 5) { \
        btn_event_t e = button_update(&b, level, t, 500); clicks += e == BTN_CLICK; holds += e == BTN_HOLD; reps += e == BTN_REPEAT; }
    RUN((t / 5) & 1, 0, 60);                CHECK(!clicks);      // bounce alone does nothing
    RUN(true, 60, 200); RUN(false, 200, 300); CHECK(clicks == 1 && !holds);
    RUN(true, 300, 1600); RUN(false, 1600, 1700);
    CHECK(clicks == 1 && holds == 1 && reps == 3);               // a hold is not also a click
}

// A stand-in VS1053: checks every rule the datasheet sets for the bus, drains
// its buffer in simulated time, and records the audio it would have played.
static struct {
    bool present, in_reset, hang, starved;
    uint16_t reg[16];
    int fifo, rate, cancel_left, bad, starts, ms;
    uint8_t head[44];
    int head_n;
    uint8_t *pcm;
    int pcm_n;
} F;
static bool fk_dreq(void) { return F.present && !F.in_reset && !F.hang && 2048 - F.fifo >= 32; }
static void fk_reset(bool on)
{
    F.in_reset = on;
    memset(F.reg, 0, sizeof F.reg);
    F.reg[0] = 0x4800; F.reg[1] = 0x0040;
    F.fifo = F.rate = F.cancel_left = F.head_n = 0;
}
static void fk_delay(int ms)
{
    F.ms += ms;
    F.fifo -= F.rate ? F.rate * 4 * ms / 1000 : F.fifo;
    if (F.fifo < 0) { F.fifo = 0; if (F.rate) F.starved = true; }
}
static void fk_sci(const uint8_t *tx, uint8_t *rx)
{
    memset(rx, 0xFF, 4);
    if (!F.present) return;
    if (!fk_dreq()) F.bad++;
    uint8_t r = tx[1] & 15;
    if (tx[0] == 2) {
        F.reg[r] = tx[2] << 8 | tx[3];
        if (r == 0 && (F.reg[0] & 8)) F.cancel_left = 300;
    } else if (tx[0] == 3) {
        uint16_t v = r == 6 && F.reg[7] == 0x1E06 ? 0 : F.reg[r];
        rx[2] = v >> 8; rx[3] = v & 0xFF;
    } else F.bad++;
}
static void fk_sdi(const uint8_t *d, int n)
{
    if (!fk_dreq() || n > 32 || n < 1) F.bad++;
    if (F.cancel_left) {
        F.cancel_left -= n;
        if (F.cancel_left <= 0) { F.cancel_left = 0; F.reg[0] &= ~8; F.rate = F.fifo = F.head_n = 0; }
        return;
    }
    for (int i = 0; i < n; i++) {
        if (F.rate) { F.pcm[F.pcm_n++] = d[i]; F.fifo++; continue; }
        if (F.head_n < 4 && d[i] != "RIFF"[F.head_n]) { F.head_n = 0; continue; }
        F.head[F.head_n++] = d[i];
        if (F.head_n < 44) continue;
        uint8_t *h = F.head;
        F.rate = h[24] | h[25] << 8;
        F.starts++;
        CHECK(!memcmp(h + 8, "WAVEfmt ", 8) && !memcmp(h + 36, "data", 4) && h[20] == 1 && h[22] == 2 && h[34] == 16);
        CHECK(h[40] == 0xFF && h[41] == 0xFF && h[42] == 0xFF && h[43] == 0xFF);
        CHECK((h[28] | h[29] << 8 | h[30] << 16) == F.rate * 4 && h[32] == 4);
    }
}
static const vs1053_io_t fk = {fk_sci, fk_sdi, fk_dreq, fk_reset, fk_delay};

static void test_vs1053(void)
{
    static int16_t tone[MP3_MAX_FRAMES * 2];
    for (int i = 0; i < MP3_MAX_FRAMES * 2; i++) tone[i] = i * 37 - 20000;
    F.pcm = malloc(4 << 20);
    CHECK(!vs1053_init(&fk));                        // nothing connected
    F.present = true;
    CHECK(vs1053_init(&fk));
    CHECK(F.reg[3] == 0x8800 && F.reg[11] == 0xFEFE);
    CHECK(!vs1053_write(tone, 10));                  // not started yet
    static const int rates[] = {44100, 48000, 32000, 22050, 24000, 16000, 11025, 12000, 8000};
    for (int r = 0; r < 9; r++) {                    // each switch cancels the last stream
        F.pcm_n = 0;
        F.starved = false;
        CHECK(vs1053_start(rates[r]) && F.rate == rates[r] && F.starts == r + 1);
        int t0 = F.ms, blocks = 20;
        for (int i = 0; i < blocks; i++) CHECK(vs1053_write(tone, MP3_MAX_FRAMES));
        CHECK(F.pcm_n == blocks * (int)sizeof tone && !F.starved);
        for (int i = 0; i < blocks; i++) CHECK(!memcmp(F.pcm + i * sizeof tone, tone, sizeof tone));
        double want = (blocks * sizeof tone - 2048.0) * 1000 / (rates[r] * 4);
        CHECK(fabs(F.ms - t0 - want) < 5);           // paced by the chip, in real time
    }
    CHECK(!vs1053_start(96000));
    CHECK(vs1053_set_volume(VOLUME_MAX) && F.reg[11] == 0x0000);
    CHECK(vs1053_set_volume(VOLUME_MAX - 1) && F.reg[11] == 0x0303);     // 1.5 dB
    CHECK(vs1053_set_volume(1) && F.reg[11] == 0x7575);
    CHECK(vs1053_set_volume(0) && F.reg[11] == 0xFEFE);
    CHECK(F.bad == 0);                               // never spoke while DREQ was low
    F.hang = true;                                   // a dead chip must not hang the player
    CHECK(!vs1053_write(tone, MP3_MAX_FRAMES) && !vs1053_set_volume(5));
    F.hang = false;
    CHECK(vs1053_init(&fk) && vs1053_start(44100) && vs1053_write(tone, 100));
    free(F.pcm);
}

int main(int argc, char **argv)
{
    if (argc != 2) { fprintf(stderr, "usage: %s FIXTURE_DIR\n", argv[0]); return 2; }
    snprintf(dir, sizeof dir, "%s", argv[1]);
    test_decode("Alpha/First/01.mp3", "ref/01.raw", 6 * 44100, 44100);
    test_decode("Alpha/First/02.mp3", "ref/02.raw", 5 * 44100, 44100);
    test_decode("Beta/moon.mp3", NULL, 4 * 48000, 48000);
    test_decode("Edge/long.mp3", NULL, 4 * 22050, 22050);
    test_decode("Edge/No Tags Here.MP3", NULL, 3 * 8000, 8000);
    test_decode("Edge/art.mp3", NULL, 3 * 44100, 44100);
    test_seek("Alpha/First/01.mp3");
    test_seek("Alpha/First/02.mp3");
    CHECK(!mp3file_open(P("Edge/garbage.mp3")));
    test_junk();
    CHECK(!mp3file_open(P("Edge/empty.mp3")));
    CHECK(!mp3file_open(P("nope.mp3")));
    library_t l;
    test_library(&l);
    test_player(&l);
    library_free(&l);
    test_ascii();
    test_buttons();
    test_vs1053();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
