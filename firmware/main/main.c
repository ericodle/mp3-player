#include <string.h>
#include "board.h"
#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hw.h"
#include "lvgl.h"
#include "nvs_flash.h"

#define DIM_MS        20000
#define SCREEN_OFF_MS 40000
#define SLEEP_MS      (10 * 60 * 1000)
#define LOW_BATT_MV   3300

// Survives a restart: which mode to boot into.
#define BOOT_USB    0x55534221u
#define BOOT_RESCAN 0x5343414Eu
RTC_NOINIT_ATTR static uint32_t boot_mode;

static const char *TAG = "main";
static library_t lib;
static player_t player;

typedef struct { uint32_t pos_ms; uint8_t volume, shuffle, repeat; char path[512]; } saved_t;

static uint32_t now_ms(void) { return esp_timer_get_time() / 1000; }

static void restart_into(uint32_t mode)
{
    boot_mode = mode;
    esp_restart();
}

static void state_save(void)
{
    static saved_t s, last;
    player_status_t st;
    memset(&s, 0, sizeof s);
    audio_lock();
    player_get_status(&player, &st);
    audio_unlock();
    s.pos_ms = st.pos_ms;
    s.volume = st.volume;
    s.shuffle = st.shuffle;
    s.repeat = st.repeat;
    if (st.track >= 0) strlcpy(s.path, lib_str(&lib, lib.tracks[st.track].path), sizeof s.path);
    if (!memcmp(&s, &last, sizeof s)) return;           // spare the flash
    nvs_handle_t h;
    if (nvs_open("player", NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_blob(h, "state", &s, sizeof s) == ESP_OK && nvs_commit(h) == ESP_OK) last = s;
    nvs_close(h);
}

static void state_load(void)
{
    static saved_t s;
    size_t n = sizeof s;
    nvs_handle_t h;
    if (nvs_open("player", NVS_READONLY, &h) != ESP_OK) return;
    if (nvs_get_blob(h, "state", &s, &n) == ESP_OK && n == sizeof s) {
        s.path[sizeof s.path - 1] = 0;
        player.volume = s.volume > VOLUME_MAX ? VOLUME_MAX / 2 : s.volume;
        player.shuffle = s.shuffle;
        player.repeat = s.repeat % 3;
        int t = s.path[0] ? library_find_path(&lib, s.path) : -1;
        if (t >= 0) player_restore(&player, t, s.pos_ms);
    }
    nvs_close(h);
}

static void go_to_sleep(void)
{
    ESP_LOGI(TAG, "sleeping");
    audio_lock();
    if (player.state == PLAYER_PLAYING) player.state = PLAYER_PAUSED;
    audio_unlock();
    state_save();
    display_off();
    audio_off();
    audio_lock();                                       // stops the decoder for good
    storage_unmount();
    // Keep the backlight and audio chip off while the chip is asleep.
    gpio_set_direction(PIN_LCD_BL, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_LCD_BL, 0);
    gpio_hold_en(PIN_LCD_BL);
    gpio_hold_en(PIN_VS_RST);
    while (!gpio_get_level(PIN_BTN_CENTER) || !gpio_get_level(PIN_BTN_DOWN)) vTaskDelay(10);
    rtc_gpio_pullup_en(PIN_BTN_CENTER);
    rtc_gpio_pulldown_dis(PIN_BTN_CENTER);
    esp_sleep_enable_ext0_wakeup(PIN_BTN_CENTER, 0);
    esp_deep_sleep_start();
}

static void do_rescan(void) { state_save(); restart_into(BOOT_RESCAN); }
static void do_usb(void) { state_save(); restart_into(BOOT_USB); }
static const ui_hooks_t hooks = {audio_lock, audio_unlock, do_rescan, do_usb, go_to_sleep};

static void notice(const char *title, const char *body)
{
    ui_message(title, body);
    lv_refr_now(NULL);
    display_backlight(80);
}

static void scan_progress(uint32_t n, void *ctx)
{
    static uint32_t last;
    if (now_ms() - last < 250) return;
    last = now_ms();
    char b[48];
    snprintf(b, sizeof b, "%u songs so far", (unsigned)n);
    notice("Reading library", b);
}

// Shows an error and restarts when center is pressed.
static void fatal(const char *title, const char *body)
{
    ESP_LOGE(TAG, "%s: %s", title, body);
    notice(title, body);
    while (gpio_get_level(PIN_BTN_CENTER)) vTaskDelay(pdMS_TO_TICKS(20));
    esp_restart();
}

static void run_usb_mode(void)
{
    notice("USB drive", "Connecting...");
    if (usb_drive_start() != ESP_OK) fatal("No SD card", "Insert a card, then press the center button.");
    notice("USB drive", "Copy music from your computer, eject the drive, then press Menu (up).");
    while (input_menu_pressed()) vTaskDelay(pdMS_TO_TICKS(20));
    while (!input_menu_pressed()) vTaskDelay(pdMS_TO_TICKS(20));
    restart_into(BOOT_RESCAN);
}

void app_main(void)
{
    uint32_t mode = boot_mode;
    boot_mode = 0;
    gpio_hold_dis(PIN_LCD_BL);
    gpio_hold_dis(PIN_VS_RST);
    rtc_gpio_deinit(PIN_BTN_CENTER);
    gpio_set_direction(PIN_PERIPH_EN, GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_PERIPH_EN, 1);

    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }
    ESP_ERROR_CHECK(input_init());
    ESP_ERROR_CHECK(display_init());
    if (mode == BOOT_USB) run_usb_mode();
    notice("Starting", "");

    i2c_master_bus_handle_t bus;
    i2c_master_bus_config_t bc = {.i2c_port = -1, .sda_io_num = PIN_SDA, .scl_io_num = PIN_SCL,
                                  .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7,
                                  .flags.enable_internal_pullup = true};
    ESP_ERROR_CHECK(i2c_new_master_bus(&bc, &bus));
    battery_init(bus);
    if (audio_init() != ESP_OK) fatal("Audio board not found", "Check its wiring: 3V, GND, SCK, MOSI, MISO, MP3CS, DREQ, and rst.");
    e = storage_mount();
    if (e == ESP_ERR_NOT_FOUND) fatal("No SD card", "Insert a card, then press the center button.");
    if (e != ESP_OK) fatal("Can't read the card", "Format it as FAT32, then press the center button.");

    if (!library_load(&lib, SD_ROOT, mode == BOOT_RESCAN, scan_progress, NULL))
        fatal("Out of memory", "The library is too big for this board.");
    ESP_LOGI(TAG, "%u tracks%s; free: %u internal, %u PSRAM", (unsigned)lib.count, lib.truncated ? " (truncated)" : "",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    player_init(&player, &lib, esp_random());
    state_load();
    ESP_ERROR_CHECK(audio_start(&player));
    ui_start(&lib, &player, &hooks);

    uint32_t last_input = now_ms(), last_batt = 0, last_play = now_ms(), last_save = now_ms();
    int light = -1, low = 0;
    bool batt_seen = false;
    for (;;) {
        uint32_t now = now_ms();
        ui_key_t key;
        int arg;
        bool sleep_req = false;
        while (input_poll(now, &key, &arg, &sleep_req)) {
            // With the screen off, the first touch of a menu control just wakes it.
            bool dark = light == 0;
            last_input = now;
            if (!dark || key == KEY_PLAY || key == KEY_NEXT || key == KEY_PREV) ui_key(key, arg);
        }
        if (sleep_req) go_to_sleep();
        ui_tick(now);
        uint32_t wait = lv_timer_handler();

        uint32_t idle = now - last_input;
        int want = idle > SCREEN_OFF_MS ? 0 : idle > DIM_MS ? 15 : 80;
        if (want != light) display_backlight(light = want);

        static player_state_t was;
        // Never while playing: a flash write stalls both cores for longer than
        // the audio chip's 12 ms buffer lasts.
        if (player.state != PLAYER_PLAYING && (player.state != was || now - last_save > 60000)) {
            last_save = now;
            state_save();
        }
        was = player.state;
        if (player.state == PLAYER_PLAYING) last_play = now;
        if (now - last_play > SLEEP_MS && idle > SLEEP_MS) go_to_sleep();

        if (!batt_seen || now - last_batt > 5000) {
            batt_seen = true;
            last_batt = now;
            int pct, mv;
            bool chg;
            if (battery_read(&pct, &mv, &chg)) {
                ui_set_battery(pct, chg);
                low = mv < LOW_BATT_MV && !chg ? low + 1 : 0;
                if (low >= 3) go_to_sleep();
            } else {
                ui_set_battery(-1, false);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(wait < 5 ? wait + 1 : 5));
    }
}
