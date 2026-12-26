// Screen and controls, drawn with LVGL. Runs in the one task that owns LVGL.
#pragma once
#include "library.h"
#include "player.h"

typedef enum {
    KEY_SCROLL,         // arg: signed detents
    KEY_SELECT, KEY_MENU, KEY_PLAY,
    KEY_NEXT, KEY_PREV,
    KEY_FORWARD, KEY_REWIND,            // left/right held
} ui_key_t;

typedef struct {
    void (*lock)(void), (*unlock)(void);        // guards the player
    void (*rescan)(void);
    void (*usb_mode)(void);
    void (*sleep)(void);
} ui_hooks_t;

void ui_init(void);                             // after lv_init() and a display
void ui_message(const char *title, const char *body);      // full-screen notice
void ui_start(const library_t *lib, player_t *player, const ui_hooks_t *hooks);
void ui_key(ui_key_t key, int arg);
void ui_tick(uint32_t now_ms);
void ui_set_battery(int percent, bool charging);           // percent < 0: hide
