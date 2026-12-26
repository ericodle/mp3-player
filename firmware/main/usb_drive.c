#include "esp_check.h"
#include "hw.h"
#include "tinyusb.h"
#include "tusb_msc_storage.h"

static const char *TAG = "usb";
static sdmmc_card_t card;

// The card is never mounted here while the PC has it: two owners of one FAT
// file system would corrupt it. That is why USB mode is its own boot.
esp_err_t usb_drive_start(void)
{
    ESP_RETURN_ON_ERROR(storage_card_init(&card), TAG, "card");
    const tinyusb_msc_sdmmc_config_t mc = {.card = &card};
    ESP_RETURN_ON_ERROR(tinyusb_msc_storage_init_sdmmc(&mc), TAG, "msc");
    const tinyusb_config_t tc = {0};                    // default descriptors
    return tinyusb_driver_install(&tc);
}
