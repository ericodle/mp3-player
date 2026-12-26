// TLV320DAC3100, set up in the order the datasheet gives (section 6.3.10.15).
// Its PLL runs from the I2S bit clock, so no master clock wire is needed.
#include "board.h"
#include "dac_clock.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hw.h"

static const char *TAG = "dac";
static i2c_master_dev_handle_t dev;
static SemaphoreHandle_t mtx;           // page select + write must not interleave
static int cur_page = -1;

static esp_err_t wr(int page, uint8_t reg, uint8_t val)
{
    if (!dev) return ESP_ERR_INVALID_STATE;
    esp_err_t e = ESP_OK;
    xSemaphoreTake(mtx, portMAX_DELAY);
    if (page != cur_page) {
        e = i2c_master_transmit(dev, (uint8_t[]){0, page}, 2, 100);
        cur_page = e == ESP_OK ? page : -1;
    }
    if (e == ESP_OK) e = i2c_master_transmit(dev, (uint8_t[]){reg, val}, 2, 100);
    xSemaphoreGive(mtx);
    return e;
}
#define WR(p, r, v) ESP_RETURN_ON_ERROR(wr(p, r, v), TAG, "write p%d r%d", p, r)

esp_err_t dac_init(i2c_master_bus_handle_t bus)
{
    mtx = xSemaphoreCreateMutex();
    gpio_config_t io = {.pin_bit_mask = 1ULL << PIN_DAC_RST, .mode = GPIO_MODE_OUTPUT};
    gpio_config(&io);
    gpio_set_level(PIN_DAC_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(PIN_DAC_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(10));

    ESP_RETURN_ON_ERROR(i2c_master_probe(bus, 0x18, 100), TAG, "no DAC at 0x18");
    i2c_device_config_t cfg = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = 0x18, .scl_speed_hz = 400000};
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &cfg, &dev), TAG, "add");

    WR(0, 1, 0x01);                     // software reset
    cur_page = -1;
    vTaskDelay(pdMS_TO_TICKS(10));
    WR(0, 4, 0x07);                     // PLL input = BCLK, codec clock = PLL
    WR(0, 27, 0x00);                    // I2S, 16-bit, clocks are inputs
    WR(0, 60, 1);                       // processing block PRB_P1
    WR(0, 116, 0x00);                   // volume by register, not by pin
    ESP_RETURN_ON_ERROR(dac_set_rate(44100), TAG, "clocks");

    WR(1, 31, 0x04);                    // common mode 1.35 V
    WR(1, 33, 0x4E);                    // slow power-up, to avoid a pop
    WR(1, 35, 0x44);                    // DAC L/R to the headphone mixers
    WR(1, 40, 0x06);                    // unmute HPL, 0 dB
    WR(1, 41, 0x06);                    // unmute HPR, 0 dB
    WR(1, 31, 0xC4);                    // power up both headphone drivers
    WR(1, 36, 0x80);                    // analog volume on, 0 dB
    WR(1, 37, 0x80);
    vTaskDelay(pdMS_TO_TICKS(700));     // pop-free ramp time
    ESP_LOGI(TAG, "TLV320DAC3100 ready");
    return ESP_OK;
}

esp_err_t dac_set_rate(int hz)
{
    dac_clock_t c;
    if (!dac_clock_for_rate(hz, &c)) return ESP_ERR_NOT_SUPPORTED;
    WR(0, 64, 0x0C);                    // mute
    WR(0, 63, 0x14);                    // DACs off while the clocks change
    WR(0, 11, 0x00);
    WR(0, 12, 0x00);
    WR(0, 5, 0x00);
    WR(0, 6, c.j);
    WR(0, 7, 0);
    WR(0, 8, 0);
    WR(0, 5, 0x80 | 1 << 4 | c.r);      // PLL on, P = 1
    vTaskDelay(pdMS_TO_TICKS(15));      // lock time
    WR(0, 11, 0x80 | c.ndac);
    WR(0, 12, 0x80 | c.mdac);
    WR(0, 13, c.dosr >> 8);
    WR(0, 14, c.dosr & 0xFF);
    WR(0, 63, 0xD4);                    // both DACs on, soft-step volume
    WR(0, 64, 0x00);
    return ESP_OK;
}

void dac_set_volume(int volume)
{
    uint8_t v = (uint8_t)(int8_t)(volume_to_db(volume) * 2);    // 0.5 dB steps
    wr(0, 65, v);
    wr(0, 66, v);
    dac_mute(volume == 0);
}

void dac_mute(bool mute) { wr(0, 64, mute ? 0x0C : 0x00); }

void dac_off(void)
{
    dac_mute(true);
    wr(1, 31, 0x04);
    vTaskDelay(pdMS_TO_TICKS(50));
    gpio_set_level(PIN_DAC_RST, 0);
}
