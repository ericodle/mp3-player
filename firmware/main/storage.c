#include "board.h"
#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "esp_check.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hw.h"

static const char *TAG = "storage";
static sdmmc_card_t *mounted;

static sdmmc_slot_config_t slot(void)
{
    sdmmc_slot_config_t s = SDMMC_SLOT_CONFIG_DEFAULT();
    s.width = 4;
    s.clk = PIN_SD_CLK; s.cmd = PIN_SD_CMD;
    s.d0 = PIN_SD_D0; s.d1 = PIN_SD_D1; s.d2 = PIN_SD_D2; s.d3 = PIN_SD_D3;
    s.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    return s;
}

static sdmmc_host_t host(void)
{
    sdmmc_host_t h = SDMMC_HOST_DEFAULT();
    h.max_freq_khz = SDMMC_FREQ_HIGHSPEED;
    return h;
}

static esp_err_t card_present(void)
{
    gpio_config_t io = {.pin_bit_mask = 1ULL << PIN_SD_DET, .mode = GPIO_MODE_INPUT, .pull_down_en = 1};
    gpio_config(&io);
    vTaskDelay(pdMS_TO_TICKS(2));
    return gpio_get_level(PIN_SD_DET) ? ESP_OK : ESP_ERR_NOT_FOUND;
}

esp_err_t storage_card_init(sdmmc_card_t *card)
{
    ESP_RETURN_ON_ERROR(card_present(), TAG, "no card");
    sdmmc_host_t h = host();
    sdmmc_slot_config_t s = slot();
    ESP_RETURN_ON_ERROR(sdmmc_host_init(), TAG, "host");
    ESP_RETURN_ON_ERROR(sdmmc_host_init_slot(h.slot, &s), TAG, "slot");
    return sdmmc_card_init(&h, card);
}

esp_err_t storage_mount(void)
{
    ESP_RETURN_ON_ERROR(card_present(), TAG, "no card");
    sdmmc_host_t h = host();
    sdmmc_slot_config_t s = slot();
    esp_vfs_fat_sdmmc_mount_config_t m = {.max_files = 4, .format_if_mount_failed = false};
    ESP_RETURN_ON_ERROR(esp_vfs_fat_sdmmc_mount(SD_ROOT, &h, &s, &m, &mounted), TAG, "mount");
    sdmmc_card_print_info(stdout, mounted);
    return ESP_OK;
}

void storage_unmount(void)
{
    if (mounted) esp_vfs_fat_sdcard_unmount(SD_ROOT, mounted);
    mounted = NULL;
}
