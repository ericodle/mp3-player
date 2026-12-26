#include "board.h"
#include "buttons.h"
#include "driver/gpio.h"
#include "driver/pulse_cnt.h"
#include "esp_check.h"
#include "hw.h"

static const char *TAG = "input";
static pcnt_unit_handle_t enc;

enum { B_CENTER, B_UP, B_DOWN, B_LEFT, B_RIGHT, B_N };
static const int pins[B_N] = {PIN_BTN_CENTER, PIN_BTN_UP, PIN_BTN_DOWN, PIN_BTN_LEFT, PIN_BTN_RIGHT};
static button_t btn[B_N];

esp_err_t input_init(void)
{
    gpio_config_t io = {.mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    for (int i = 0; i < B_N; i++) io.pin_bit_mask |= 1ULL << pins[i];
    ESP_RETURN_ON_ERROR(gpio_config(&io), TAG, "gpio");

    pcnt_unit_config_t uc = {.low_limit = -10000, .high_limit = 10000, .flags.accum_count = true};
    ESP_RETURN_ON_ERROR(pcnt_new_unit(&uc, &enc), TAG, "pcnt");
    pcnt_glitch_filter_config_t f = {.max_glitch_ns = 10000};
    ESP_RETURN_ON_ERROR(pcnt_unit_set_glitch_filter(enc, &f), TAG, "filter");
    const int ab[2] = {PIN_ENC_A, PIN_ENC_B};
    for (int i = 0; i < 2; i++) {                       // full quadrature
        pcnt_chan_config_t cc = {.edge_gpio_num = ab[i], .level_gpio_num = ab[1 - i]};
        pcnt_channel_handle_t ch;
        ESP_RETURN_ON_ERROR(pcnt_new_channel(enc, &cc, &ch), TAG, "channel");
        pcnt_channel_set_edge_action(ch, i ? PCNT_CHANNEL_EDGE_ACTION_INCREASE : PCNT_CHANNEL_EDGE_ACTION_DECREASE,
                                     i ? PCNT_CHANNEL_EDGE_ACTION_DECREASE : PCNT_CHANNEL_EDGE_ACTION_INCREASE);
        pcnt_channel_set_level_action(ch, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);
        gpio_pullup_en(ab[i]);
    }
    // accum_count only carries past the limits if they are watch points.
    ESP_RETURN_ON_ERROR(pcnt_unit_add_watch_point(enc, uc.low_limit), TAG, "watch");
    ESP_RETURN_ON_ERROR(pcnt_unit_add_watch_point(enc, uc.high_limit), TAG, "watch");
    ESP_RETURN_ON_ERROR(pcnt_unit_enable(enc), TAG, "enable");
    ESP_RETURN_ON_ERROR(pcnt_unit_clear_count(enc), TAG, "clear");
    return pcnt_unit_start(enc);
}

// Returns one event per call; call until false.
bool input_poll(uint32_t now, ui_key_t *key, int *arg, bool *sleep_req)
{
    static int used;
    int count = 0;
    *arg = 0;
    pcnt_unit_get_count(enc, &count);
    int d = (count - used) / ENC_COUNTS_PER_DETENT;
    if (d) {
        used += d * ENC_COUNTS_PER_DETENT;
        *key = KEY_SCROLL;
        *arg = d * ENC_DIRECTION;
        return true;
    }
    // iPod layout: up = menu, down = play/pause, left/right = previous/next.
    static const ui_key_t click[B_N] = {KEY_SELECT, KEY_MENU, KEY_PLAY, KEY_PREV, KEY_NEXT};
    for (int i = 0; i < B_N; i++) {
        btn_event_t e = button_update(&btn[i], !gpio_get_level(pins[i]), now, i == B_DOWN ? 1500 : 500);
        if (e == BTN_CLICK) { *key = click[i]; return true; }
        if (e == BTN_HOLD && i == B_DOWN) { *sleep_req = true; return false; }
        if ((e == BTN_HOLD || e == BTN_REPEAT) && (i == B_LEFT || i == B_RIGHT)) {
            *key = i == B_LEFT ? KEY_REWIND : KEY_FORWARD;
            return true;
        }
    }
    return false;
}

bool input_menu_pressed(void) { return !gpio_get_level(PIN_BTN_UP); }
