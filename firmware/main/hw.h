#pragma once
#include <stdbool.h>
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "player.h"
#include "sdmmc_cmd.h"
#include "ui.h"

// dac.c: TLV320DAC3100 headphone DAC
esp_err_t dac_init(i2c_master_bus_handle_t bus);
esp_err_t dac_set_rate(int hz);         // bit clock must be running; leaves it unmuted
void dac_set_volume(int volume);        // 0 .. VOLUME_MAX
void dac_mute(bool mute);
void dac_off(void);

// audio.c: decoder task -> chunk queue -> I2S task
esp_err_t audio_init(void);             // starts I2S so the DAC has a clock
esp_err_t audio_start(player_t *p);     // starts the tasks
void audio_lock(void);
void audio_unlock(void);

// display.c: ST7789 + LVGL
esp_err_t display_init(void);
void display_backlight(int percent);
void display_off(void);

// input.c: ANO wheel
esp_err_t input_init(void);
bool input_poll(uint32_t now_ms, ui_key_t *key, int *arg, bool *sleep_req);
bool input_menu_pressed(void);          // raw level, for USB mode

// storage.c
#define SD_ROOT "/sd"
esp_err_t storage_card_init(sdmmc_card_t *card);        // raw card, for USB mode
esp_err_t storage_mount(void);
void storage_unmount(void);

// usb_drive.c: serves the card over USB; returns only on error
esp_err_t usb_drive_start(void);

// battery.c: MAX17048
void battery_init(i2c_master_bus_handle_t bus);
bool battery_read(int *percent, int *millivolts, bool *charging);
