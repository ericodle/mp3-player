#include "ui.h"
#include "lvgl.h"
#include <stdio.h>
#include <string.h>

#define W 320
#define H 240
#define BAR_H 28
#define ROW_H 30
#define ROWS ((H - BAR_H) / ROW_H)

#define C_BG     lv_color_hex(0x0F1115)
#define C_BAR    lv_color_hex(0x181B21)
#define C_TEXT   lv_color_hex(0xF1F1EE)
#define C_DIM    lv_color_hex(0x8D93A0)
#define C_TRACK  lv_color_hex(0x2B303A)
#define C_ACCENT lv_color_hex(0xF2A93B)

typedef enum { S_MAIN, S_SONGS, S_ARTISTS, S_ALBUMS, S_ARTIST, S_ALBUM, S_SETTINGS, S_NOW } screen_t;
typedef struct { screen_t kind; uint32_t arg; int sel, top; } view_t;

static const char *const MAIN_ITEMS[] = {"Now Playing", "Songs", "Artists", "Albums", "Settings"};
enum { SET_SHUFFLE, SET_REPEAT, SET_RESCAN, SET_USB, SET_SLEEP, SET_COUNT };
static const char *const SET_ITEMS[] = {"Shuffle", "Repeat", "Rescan library", "USB drive mode", "Sleep"};
static const char *const REPEAT_NAMES[] = {"Off", "All", "One"};

static const library_t *lib;
static player_t *pl;
static const ui_hooks_t *hooks;
static view_t stack[6];
static int depth;

static lv_obj_t *bar_title, *bar_state, *bar_batt;
static lv_obj_t *list, *rows[ROWS], *row_l[ROWS], *row_r[ROWS], *thumb, *empty;
static lv_obj_t *now, *n_count, *n_title, *n_artist, *n_album, *n_prog, *n_pos, *n_dur, *n_modes, *n_vol, *n_vol_lbl;
static lv_obj_t *msg, *msg_t, *msg_b;
static int shown_track = -2;
static uint32_t vol_until, now_ms_, last_refresh;

static view_t *V(void) { return &stack[depth]; }

static lv_obj_t *box(lv_obj_t *p, int x, int y, int w, int h, lv_color_t c, bool fill)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    if (fill) {
        lv_obj_set_style_bg_color(o, c, 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    }
    return o;
}

static lv_obj_t *text(lv_obj_t *p, const lv_font_t *f, lv_color_t c, int x, int y, int w, lv_text_align_t a)
{
    lv_obj_t *o = lv_label_create(p);
    lv_obj_set_style_text_font(o, f, 0);
    lv_obj_set_style_text_color(o, c, 0);
    lv_obj_set_style_text_align(o, a, 0);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, lv_font_get_line_height(f));
    lv_label_set_long_mode(o, LV_LABEL_LONG_MODE_CLIP);
    lv_label_set_text(o, "");
    return o;
}

static void show(lv_obj_t *o, bool on)
{
    if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void set_text(lv_obj_t *o, const char *s)        // skip needless redraws
{
    if (strcmp(lv_label_get_text(o), s)) lv_label_set_text(o, s);
}

static void status(player_status_t *s)
{
    hooks->lock();
    player_get_status(pl, s);
    hooks->unlock();
}

static lv_obj_t *bar(lv_obj_t *p, int x, int y, int w, int h)
{
    lv_obj_t *b = lv_bar_create(p);
    lv_obj_remove_style_all(b);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, h / 2, LV_PART_MAIN);
    lv_obj_set_style_bg_color(b, C_TRACK, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(b, h / 2, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(b, C_ACCENT, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_INDICATOR);
    return b;
}

void ui_init(void)
{
    lv_obj_t *s = lv_screen_active();
    lv_obj_set_style_bg_color(s, C_BG, 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *b = box(s, 0, 0, W, BAR_H, C_BAR, true);
    bar_title = text(b, &lv_font_montserrat_16, C_TEXT, 10, 5, 210, LV_TEXT_ALIGN_LEFT);
    bar_state = text(b, &lv_font_montserrat_16, C_ACCENT, 222, 5, 20, LV_TEXT_ALIGN_CENTER);
    bar_batt = text(b, &lv_font_montserrat_16, C_DIM, 242, 5, 70, LV_TEXT_ALIGN_RIGHT);

    list = box(s, 0, BAR_H, W, H - BAR_H, C_BG, true);
    for (int i = 0; i < ROWS; i++) {
        rows[i] = box(list, 0, 1 + i * ROW_H, W, ROW_H, C_ACCENT, true);
        row_l[i] = text(rows[i], &lv_font_montserrat_16, C_TEXT, 10, 6, 284, LV_TEXT_ALIGN_LEFT);
        row_r[i] = text(rows[i], &lv_font_montserrat_16, C_DIM, 236, 6, 70, LV_TEXT_ALIGN_RIGHT);
    }
    thumb = box(list, W - 4, 0, 3, 20, C_DIM, true);
    empty = text(list, &lv_font_montserrat_16, C_DIM, 20, 80, W - 40, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_height(empty, 60);

    now = box(s, 0, BAR_H, W, H - BAR_H, C_BG, true);
    n_count = text(now, &lv_font_montserrat_16, C_DIM, 16, 14, 150, LV_TEXT_ALIGN_LEFT);
    n_modes = text(now, &lv_font_montserrat_16, C_ACCENT, 170, 14, 134, LV_TEXT_ALIGN_RIGHT);
    n_title = text(now, &lv_font_montserrat_24, C_TEXT, 16, 44, W - 32, LV_TEXT_ALIGN_LEFT);
    lv_label_set_long_mode(n_title, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    n_artist = text(now, &lv_font_montserrat_16, C_TEXT, 16, 80, W - 32, LV_TEXT_ALIGN_LEFT);
    n_album = text(now, &lv_font_montserrat_16, C_DIM, 16, 103, W - 32, LV_TEXT_ALIGN_LEFT);
    lv_label_set_long_mode(n_artist, LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_long_mode(n_album, LV_LABEL_LONG_MODE_DOTS);
    n_prog = bar(now, 16, 150, W - 32, 6);
    n_pos = text(now, &lv_font_montserrat_16, C_DIM, 16, 164, 100, LV_TEXT_ALIGN_LEFT);
    n_dur = text(now, &lv_font_montserrat_16, C_DIM, W - 116, 164, 100, LV_TEXT_ALIGN_RIGHT);
    n_vol_lbl = text(now, &lv_font_montserrat_16, C_TEXT, 16, 164, 24, LV_TEXT_ALIGN_LEFT);
    lv_label_set_text(n_vol_lbl, LV_SYMBOL_VOLUME_MAX);
    n_vol = bar(now, 46, 171, W - 62, 6);
    lv_bar_set_range(n_vol, 0, VOLUME_MAX);

    msg = box(s, 0, 0, W, H, C_BG, true);
    msg_t = text(msg, &lv_font_montserrat_24, C_TEXT, 16, 76, W - 32, LV_TEXT_ALIGN_CENTER);
    msg_b = text(msg, &lv_font_montserrat_16, C_DIM, 20, 116, W - 40, LV_TEXT_ALIGN_CENTER);
    lv_obj_set_height(msg_b, 90);
    lv_label_set_long_mode(msg_b, LV_LABEL_LONG_MODE_WRAP);
}

void ui_message(const char *title, const char *body)
{
    set_text(msg_t, title);
    set_text(msg_b, body);
    show(msg, true);
}

static int list_count(const view_t *v)
{
    switch (v->kind) {
    case S_MAIN: return 5;
    case S_SETTINGS: return SET_COUNT;
    case S_SONGS: return lib->count;
    case S_ARTISTS: return lib->artist_count;
    case S_ALBUMS: return lib->album_count;
    case S_ARTIST: return lib->artists[v->arg].count;
    case S_ALBUM: return lib->albums[v->arg].count;
    default: return 0;
    }
}

// The track list a song view plays from.
static const uint32_t *view_tracks(const view_t *v)
{
    if (v->kind == S_SONGS) return lib->by_title;
    if (v->kind == S_ARTIST) return lib->by_artist + lib->artists[v->arg].start;
    if (v->kind == S_ALBUM) return lib->by_album + lib->albums[v->arg].start;
    return NULL;
}

static const char *view_title(const view_t *v)
{
    switch (v->kind) {
    case S_MAIN: return "Music";
    case S_SONGS: return "Songs";
    case S_ARTISTS: return "Artists";
    case S_ALBUMS: return "Albums";
    case S_ARTIST: return lib_str(lib, lib->artists[v->arg].name);
    case S_ALBUM: return lib_str(lib, lib->albums[v->arg].name);
    case S_SETTINGS: return "Settings";
    default: return "Now Playing";
    }
}

static void row_text(const view_t *v, int i, const char **l, char *r, size_t rn, const player_status_t *st)
{
    r[0] = 0;
    const uint32_t *t = view_tracks(v);
    if (t) {
        *l = lib_str(lib, lib->tracks[t[i]].title);
        if (st->track == (int)t[i]) snprintf(r, rn, "%s", LV_SYMBOL_VOLUME_MAX);
    } else if (v->kind == S_MAIN) {
        *l = MAIN_ITEMS[i];
        snprintf(r, rn, "%s", LV_SYMBOL_RIGHT);
    } else if (v->kind == S_SETTINGS) {
        *l = SET_ITEMS[i];
        if (i == SET_SHUFFLE) snprintf(r, rn, "%s", st->shuffle ? "On" : "Off");
        if (i == SET_REPEAT) snprintf(r, rn, "%s", REPEAT_NAMES[st->repeat]);
    } else {
        const group_t *g = v->kind == S_ARTISTS ? &lib->artists[i] : &lib->albums[i];
        *l = lib_str(lib, g->name);
        snprintf(r, rn, "%u", (unsigned)g->count);
    }
}

static void draw_list(const player_status_t *st)
{
    view_t *v = V();
    int n = list_count(v);
    if (v->sel < v->top) v->top = v->sel;
    if (v->sel >= v->top + ROWS) v->top = v->sel - ROWS + 1;
    for (int r = 0; r < ROWS; r++) {
        int i = v->top + r;
        show(rows[r], i < n);
        if (i >= n) continue;
        const char *l = "";
        char right[24];
        row_text(v, i, &l, right, sizeof right, st);
        bool sel = i == v->sel;
        lv_obj_set_style_bg_opa(rows[r], sel ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
        lv_obj_set_style_text_color(row_l[r], sel ? C_BG : C_TEXT, 0);
        lv_obj_set_style_text_color(row_r[r], sel ? C_BG : C_DIM, 0);
        lv_obj_set_width(row_l[r], right[0] ? 236 : 290);
        // Only the selected row scrolls when its text is too long.
        lv_label_long_mode_t m = sel ? LV_LABEL_LONG_MODE_SCROLL_CIRCULAR : LV_LABEL_LONG_MODE_DOTS;
        if (lv_label_get_long_mode(row_l[r]) != m) lv_label_set_long_mode(row_l[r], m);
        set_text(row_l[r], l);
        set_text(row_r[r], right);
    }
    show(thumb, n > ROWS);
    if (n > ROWS) {
        int span = H - BAR_H, h = span * ROWS / n;
        if (h < 16) h = 16;
        lv_obj_set_height(thumb, h);
        lv_obj_set_y(thumb, (span - h) * v->top / (n - ROWS));
    }
    show(empty, n == 0);
    if (!n) set_text(empty, "No MP3 files found.\nCopy some to the SD card.");
}

static void fmt_time(char *b, size_t n, uint32_t ms)
{
    unsigned s = ms / 1000;
    if (s >= 3600) snprintf(b, n, "%u:%02u:%02u", s / 3600, s / 60 % 60, s % 60);
    else snprintf(b, n, "%u:%02u", s / 60, s % 60);
}

static void draw_now(const player_status_t *st)
{
    char b[64];
    if (st->track != shown_track) {
        shown_track = st->track;
        const track_t *t = st->track >= 0 ? &lib->tracks[st->track] : NULL;
        set_text(n_title, t ? lib_str(lib, t->title) : "Nothing playing");
        set_text(n_artist, t ? lib_str(lib, t->artist) : "Pick a song from the menu");
        set_text(n_album, t ? lib_str(lib, t->album) : "");
    }
    b[0] = 0;
    if (st->queue_count) snprintf(b, sizeof b, "%u of %u", (unsigned)st->queue_pos + 1, (unsigned)st->queue_count);
    set_text(n_count, b);
    snprintf(b, sizeof b, "%s%s%s%s", st->shuffle ? LV_SYMBOL_SHUFFLE : "", st->shuffle && st->repeat ? "  " : "",
             st->repeat ? LV_SYMBOL_LOOP : "", st->repeat == REPEAT_ONE ? " 1" : "");
    set_text(n_modes, b);

    lv_bar_set_range(n_prog, 0, st->dur_ms ? st->dur_ms / 100 : 1);
    lv_bar_set_value(n_prog, st->track >= 0 ? st->pos_ms / 100 : 0, LV_ANIM_OFF);
    fmt_time(b, sizeof b, st->pos_ms);
    set_text(n_pos, st->track >= 0 ? b : "");
    fmt_time(b, sizeof b, st->dur_ms);
    set_text(n_dur, st->track >= 0 ? b : "");

    bool vol = (int32_t)(vol_until - now_ms_) > 0;
    show(n_vol, vol);
    show(n_vol_lbl, vol);
    show(n_pos, !vol);
    show(n_dur, !vol);
    lv_bar_set_value(n_vol, st->volume, LV_ANIM_OFF);
}

static void refresh(void)
{
    player_status_t st;
    status(&st);
    view_t *v = V();
    set_text(bar_title, view_title(v));
    set_text(bar_state, st.state == PLAYER_PLAYING ? LV_SYMBOL_PLAY : st.state == PLAYER_PAUSED ? LV_SYMBOL_PAUSE : "");
    show(list, v->kind != S_NOW);
    show(now, v->kind == S_NOW);
    if (v->kind == S_NOW) draw_now(&st);
    else draw_list(&st);
}

void ui_start(const library_t *l, player_t *p, const ui_hooks_t *h)
{
    lib = l;
    pl = p;
    hooks = h;
    depth = 0;
    stack[0] = (view_t){S_MAIN, 0, 0, 0};
    shown_track = -2;
    lv_label_set_long_mode(bar_title, LV_LABEL_LONG_MODE_DOTS);
    show(msg, false);
    refresh();
}

static void push(screen_t k, uint32_t arg)
{
    if (depth + 1 >= (int)(sizeof stack / sizeof *stack)) return;
    stack[++depth] = (view_t){k, arg, 0, 0};
}

static void select_row(void)
{
    view_t *v = V();
    if (!list_count(v)) return;
    const uint32_t *t = view_tracks(v);
    if (t) {
        hooks->lock();
        player_play_list(pl, t, list_count(v), v->sel);
        hooks->unlock();
        push(S_NOW, 0);
        return;
    }
    switch (v->kind) {
    case S_MAIN: {
        static const screen_t to[] = {S_NOW, S_SONGS, S_ARTISTS, S_ALBUMS, S_SETTINGS};
        push(to[v->sel], 0);
        break;
    }
    case S_ARTISTS: push(S_ARTIST, v->sel); break;
    case S_ALBUMS: push(S_ALBUM, v->sel); break;
    case S_SETTINGS:
        switch (v->sel) {
        case SET_SHUFFLE:
            hooks->lock();
            player_set_shuffle(pl, !pl->shuffle);
            hooks->unlock();
            break;
        case SET_REPEAT:
            hooks->lock();
            player_cycle_repeat(pl);
            hooks->unlock();
            break;
        case SET_RESCAN: hooks->rescan(); break;
        case SET_USB: hooks->usb_mode(); break;
        case SET_SLEEP: hooks->sleep(); break;
        }
        break;
    default: break;
    }
}

void ui_key(ui_key_t k, int arg)
{
    view_t *v = V();
    if (k == KEY_SCROLL && v->kind != S_NOW) {
        int n = list_count(v);
        // Long lists speed up as the wheel spins faster.
        static uint32_t last;
        static int speed;
        speed = now_ms_ - last < 90 ? speed + 1 : 0;
        last = now_ms_;
        if (n > 60 && speed > 8) arg *= speed > 40 ? 20 : speed > 20 ? 8 : 3;
        v->sel += arg;
        if (v->sel >= n) v->sel = n - 1;
        if (v->sel < 0) v->sel = 0;
    } else if (k == KEY_MENU) {
        if (depth) depth--;
    } else if (k == KEY_SELECT && v->kind != S_NOW) {
        select_row();
    } else {
        hooks->lock();
        switch (k) {
        case KEY_SCROLL: player_add_volume(pl, arg); vol_until = now_ms_ + 1500; break;
        case KEY_SELECT: case KEY_PLAY: player_toggle(pl); break;
        case KEY_NEXT: player_next(pl); break;
        case KEY_PREV: player_prev(pl); break;
        case KEY_FORWARD: player_seek_rel(pl, 5000); break;
        case KEY_REWIND: player_seek_rel(pl, -5000); break;
        default: break;
        }
        hooks->unlock();
    }
    refresh();
}

void ui_tick(uint32_t now)
{
    now_ms_ = now;
    if (lib && now - last_refresh >= 200) {
        last_refresh = now;
        refresh();
    }
}

void ui_set_battery(int pct, bool charging)
{
    char b[24] = "";
    if (pct >= 0) {
        const char *s = pct > 85 ? LV_SYMBOL_BATTERY_FULL : pct > 60 ? LV_SYMBOL_BATTERY_3 :
                        pct > 35 ? LV_SYMBOL_BATTERY_2 : pct > 12 ? LV_SYMBOL_BATTERY_1 : LV_SYMBOL_BATTERY_EMPTY;
        snprintf(b, sizeof b, "%d%% %s", pct, charging ? LV_SYMBOL_CHARGE : s);
    }
    set_text(bar_batt, b);
}
