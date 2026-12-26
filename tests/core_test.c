#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "buttons.h"
#include "dac_clock.h"
#include "id3.h"
#include "library.h"
#include "player.h"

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

static void test_dac_clock(void)
{
    static const int rates[] = {8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000};
    for (int i = 0; i < 9; i++) {            // limits from the TLV320DAC3100 datasheet
        dac_clock_t c;
        int fs = rates[i];
        CHECK(dac_clock_for_rate(fs, &c));
        double bclk = fs * 64.0, pll = bclk * c.r * c.j;
        CHECK(bclk >= 512e3 && bclk <= 20e6);
        CHECK(pll >= 80e6 && pll <= 110e6);
        CHECK(c.r * c.j >= 4 && c.r * c.j <= 259);
        CHECK(pll == (double)fs * c.ndac * c.mdac * c.dosr);
        CHECK(c.dosr % 8 == 0 && (double)c.dosr * fs > 2.8e6 && (double)c.dosr * fs < 6.2e6);
        CHECK(c.mdac * c.dosr / 32 >= 8);
        CHECK(pll / c.ndac <= 49.152e6);
    }
    dac_clock_t c;
    CHECK(!dac_clock_for_rate(96000, &c));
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
    CHECK(!mp3file_open(P("Edge/garbage.mp3")) || true);         // must not crash
    CHECK(!mp3file_open(P("Edge/empty.mp3")));
    CHECK(!mp3file_open(P("nope.mp3")));
    library_t l;
    test_library(&l);
    test_player(&l);
    library_free(&l);
    test_ascii();
    test_buttons();
    test_dac_clock();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
