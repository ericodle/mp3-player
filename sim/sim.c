// Desktop simulator: the real UI, player, and decoder in an X11 window.
//   sim MUSIC_DIR                 interactive, sound through aplay
//   sim MUSIC_DIR --script FILE   headless; see run_script() for commands
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "lvgl.h"
#include "ui.h"

#define W 320
#define H 240
#define SCALE 2

static uint16_t fb[W * H];
static uint32_t draw_buf[W * 40];
static library_t lib;
static player_t player;
static const char *root;
static pthread_mutex_t mtx = PTHREAD_MUTEX_INITIALIZER;
static volatile bool quit;
static bool scripted, want_rescan;
static uint32_t fake_ms;

static void lock(void) { pthread_mutex_lock(&mtx); }
static void unlock(void) { pthread_mutex_unlock(&mtx); }

static uint32_t now_ms(void)
{
    if (scripted) return fake_ms;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    int w = lv_area_get_width(a);
    for (int y = a->y1; y <= a->y2; y++, px += w * 2) memcpy(&fb[y * W + a->x1], px, w * 2);
    lv_display_flush_ready(d);
}

static void do_rescan(void) { want_rescan = true; }
static void do_usb(void) { printf("[device would restart as a USB drive]\n"); }
static void do_sleep(void) { printf("[device would sleep]\n"); }
static const ui_hooks_t hooks = {lock, unlock, do_rescan, do_usb, do_sleep};

static void rescan(void)
{
    lock();
    player_free(&player);
    library_free(&lib);
    library_load(&lib, root, true, NULL, NULL);
    player_init(&player, &lib, time(NULL));
    unlock();
    ui_start(&lib, &player, &hooks);
}

static void *audio_thread(void *arg)
{
    (void)arg;
    FILE *out = NULL;
    int rate = 0;
    static int16_t pcm[MP3_MAX_FRAMES * 2];
    while (!quit) {
        audio_tag_t tag;
        lock();
        int n = player_decode(&player, pcm, &tag);
        if (n) player_mark_heard(&player, &tag);
        float g = player.volume ? powf(10, volume_to_db(player.volume) / 20) : 0;
        unlock();
        if (!n) { usleep(10000); continue; }
        if (tag.rate != rate) {
            if (out) pclose(out);
            char cmd[96];
            snprintf(cmd, sizeof cmd, "aplay -q -t raw -f S16_LE -c 2 -B 100000 -r %d", tag.rate);
            out = popen(cmd, "w");
            rate = tag.rate;
        }
        for (int i = 0; i < 2 * n; i++) pcm[i] *= g;
        if (out) { fwrite(pcm, 4, n, out); fflush(out); }
    }
    if (out) pclose(out);
    return NULL;
}

static void tick(void)
{
    if (want_rescan) { want_rescan = false; rescan(); }
    ui_tick(now_ms());
    lv_timer_handler();
}

static void run_ms(uint32_t ms)                 // script time: decode, discard
{
    static double owed;
    static int16_t pcm[MP3_MAX_FRAMES * 2];
    for (uint32_t t = 0; t < ms; t += 10) {
        fake_ms += 10;
        for (owed += 10; owed > 0;) {
            audio_tag_t tag;
            int n = player_decode(&player, pcm, &tag);
            if (!n) { owed = 0; break; }
            player_mark_heard(&player, &tag);
            owed -= n * 1000.0 / tag.rate;
        }
        tick();
    }
}

static void shot(const char *path)
{
    lv_refr_now(NULL);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); exit(1); }
    fprintf(f, "P6 %d %d 255\n", W, H);
    for (int i = 0; i < W * H; i++) {
        uint8_t c[] = {(fb[i] >> 11) * 255 / 31, ((fb[i] >> 5) & 63) * 255 / 63, (fb[i] & 31) * 255 / 31};
        fwrite(c, 3, 1, f);
    }
    fclose(f);
}

// Commands: scroll N | select | menu | play | next | prev | ff | rew | wait MS
//           shot FILE.ppm | battery PCT | status
static int run_script(const char *path)
{
    static const struct { const char *n; ui_key_t k; } keys[] = {
        {"select", KEY_SELECT}, {"menu", KEY_MENU}, {"play", KEY_PLAY}, {"next", KEY_NEXT},
        {"prev", KEY_PREV}, {"ff", KEY_FORWARD}, {"rew", KEY_REWIND},
    };
    FILE *f = fopen(path, "r");
    if (!f) { perror(path); return 1; }
    char line[256], cmd[32], arg[200];
    while (fgets(line, sizeof line, f)) {
        arg[0] = 0;
        if (sscanf(line, "%31s %199s", cmd, arg) < 1 || cmd[0] == '#') continue;
        bool ok = false;
        for (size_t i = 0; i < sizeof keys / sizeof *keys; i++)
            if (!strcmp(cmd, keys[i].n)) { ui_key(keys[i].k, 0); ok = true; }
        if (!strcmp(cmd, "scroll")) {
            int n = atoi(arg);
            for (int i = 0; i < abs(n); i++) { ui_key(KEY_SCROLL, n < 0 ? -1 : 1); run_ms(100); }
            ok = true;
        }
        if (!strcmp(cmd, "wait")) { run_ms(atoi(arg)); ok = true; }
        if (!strcmp(cmd, "shot")) { shot(arg); ok = true; }
        if (!strcmp(cmd, "battery")) { ui_set_battery(atoi(arg), false); ok = true; }
        if (!strcmp(cmd, "status")) {
            player_status_t s;
            player_get_status(&player, &s);
            printf("state=%d track=%s pos=%u dur=%u queue=%u/%u vol=%d\n", s.state,
                   s.track < 0 ? "-" : lib_str(&lib, lib.tracks[s.track].title), s.pos_ms, s.dur_ms,
                   s.queue_pos + 1, s.queue_count, s.volume);
            ok = true;
        }
        if (!ok) { fprintf(stderr, "bad command: %s", line); return 1; }
        run_ms(10);
    }
    fclose(f);
    return 0;
}

static int run_window(void)
{
    Display *d = XOpenDisplay(NULL);
    if (!d) { fprintf(stderr, "cannot open an X display\n"); return 1; }
    int s = DefaultScreen(d);
    if (DefaultDepth(d, s) < 24) { fprintf(stderr, "needs a 24-bit display\n"); return 1; }
    Window w = XCreateSimpleWindow(d, RootWindow(d, s), 0, 0, W * SCALE, H * SCALE, 0, 0, 0);
    XStoreName(d, w, "mp3-player");
    XSizeHints sh = {.flags = PMinSize | PMaxSize, .min_width = W * SCALE, .max_width = W * SCALE,
                     .min_height = H * SCALE, .max_height = H * SCALE};
    XSetWMNormalHints(d, w, &sh);
    Atom del = XInternAtom(d, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(d, w, &del, 1);
    XSelectInput(d, w, KeyPressMask | ButtonPressMask | ExposureMask);
    XMapWindow(d, w);
    static uint32_t px[W * SCALE * H * SCALE];
    XImage *img = XCreateImage(d, DefaultVisual(d, s), DefaultDepth(d, s), ZPixmap, 0, (char *)px,
                               W * SCALE, H * SCALE, 32, 0);
    pthread_t th;
    pthread_create(&th, NULL, audio_thread, NULL);
    puts("Up/Down or mouse wheel: wheel   Enter: center   Esc: menu\n"
         "Left/Right: previous/next (Shift: seek)   Space: play/pause   Q: quit");
    while (!quit) {
        while (XPending(d)) {
            XEvent e;
            XNextEvent(d, &e);
            if (e.type == ClientMessage && (Atom)e.xclient.data.l[0] == del) quit = true;
            if (e.type == ButtonPress && (e.xbutton.button == 4 || e.xbutton.button == 5))
                ui_key(KEY_SCROLL, e.xbutton.button == 4 ? -1 : 1);
            if (e.type != KeyPress) continue;
            bool shift = e.xkey.state & ShiftMask;
            switch (XLookupKeysym(&e.xkey, 0)) {
            case XK_Up: ui_key(KEY_SCROLL, -1); break;
            case XK_Down: ui_key(KEY_SCROLL, 1); break;
            case XK_Return: ui_key(KEY_SELECT, 0); break;
            case XK_Escape: case XK_BackSpace: ui_key(KEY_MENU, 0); break;
            case XK_space: ui_key(KEY_PLAY, 0); break;
            case XK_Right: ui_key(shift ? KEY_FORWARD : KEY_NEXT, 0); break;
            case XK_Left: ui_key(shift ? KEY_REWIND : KEY_PREV, 0); break;
            case XK_q: quit = true; break;
            }
        }
        tick();
        for (int y = 0; y < H * SCALE; y++)
            for (int x = 0; x < W * SCALE; x++) {
                uint32_t c = fb[y / SCALE * W + x / SCALE];
                px[y * W * SCALE + x] = (c & 0xF800) << 8 | (c & 0x07E0) << 5 | (c & 0x1F) << 3;
            }
        XPutImage(d, w, DefaultGC(d, s), img, 0, 0, 0, 0, W * SCALE, H * SCALE);
        XFlush(d);
        usleep(16000);
    }
    pthread_join(th, NULL);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2 && !(argc == 4 && !strcmp(argv[2], "--script"))) {
        fprintf(stderr, "usage: %s MUSIC_DIR [--script FILE]\n", argv[0]);
        return 2;
    }
    signal(SIGPIPE, SIG_IGN);
    root = argv[1];
    scripted = argc == 4;
    lv_init();
    lv_tick_set_cb(now_ms);
    lv_display_t *disp = lv_display_create(W, H);
    lv_display_set_flush_cb(disp, flush);
    lv_display_set_buffers(disp, draw_buf, NULL, sizeof draw_buf, LV_DISPLAY_RENDER_MODE_PARTIAL);
    ui_init();
    library_load(&lib, root, false, NULL, NULL);
    player_init(&player, &lib, scripted ? 1 : time(NULL));
    ui_start(&lib, &player, &hooks);
    ui_set_battery(82, false);
    printf("%u tracks, %u artists, %u albums\n", lib.count, lib.artist_count, lib.album_count);
    return scripted ? run_script(argv[3]) : run_window();
}
