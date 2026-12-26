// Decoding runs about 0.7 s ahead of playback, so a slow SD read never causes
// a dropout. Each chunk carries the player's generation number; after a skip
// or seek the number changes and leftover chunks are thrown away at once.
#include <string.h>
#include "board.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hw.h"
#include "vs1053.h"

#define CHUNKS 28
#define SILENCE_FRAMES 64

typedef struct { audio_tag_t tag; int frames; int16_t pcm[MP3_MAX_FRAMES * 2]; } chunk_t;

static const char *TAG = "audio";
static spi_device_handle_t sci, sdi;
static QueueHandle_t q_free, q_full;
static SemaphoreHandle_t mtx;
static player_t *pl;
static volatile bool off;

void audio_lock(void) { xSemaphoreTake(mtx, portMAX_DELAY); }
void audio_unlock(void) { xSemaphoreGive(mtx); }

static void io_sci(const uint8_t *tx, uint8_t *rx)
{
    spi_transaction_t t = {.length = 32, .flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_USE_RXDATA};
    memcpy(t.tx_data, tx, 4);
    spi_device_polling_transmit(sci, &t);
    memcpy(rx, t.rx_data, 4);
}

static void io_sdi(const uint8_t *data, int len)
{
    spi_transaction_t t = {.length = len * 8, .tx_buffer = data};
    spi_device_polling_transmit(sdi, &t);
}

static bool io_dreq(void) { return gpio_get_level(PIN_VS_DREQ); }
static void io_reset(bool active) { gpio_set_level(PIN_VS_RST, !active); }
static void io_delay(int ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }
static const vs1053_io_t io = {io_sci, io_sdi, io_dreq, io_reset, io_delay};

esp_err_t audio_init(void)
{
    mtx = xSemaphoreCreateMutex();
    gpio_config_t rst = {.pin_bit_mask = 1ULL << PIN_VS_RST, .mode = GPIO_MODE_OUTPUT};
    // Pulled down, so a missing board reads as "not ready", not as working.
    gpio_config_t dreq = {.pin_bit_mask = 1ULL << PIN_VS_DREQ, .mode = GPIO_MODE_INPUT, .pull_down_en = 1};
    gpio_config(&rst);
    gpio_config(&dreq);
    // Its own SPI bus, so screen updates never hold up the sound. Transfers are
    // 32 bytes at most, which the CPU copies faster than DMA could be set up.
    spi_bus_config_t bus = {.sclk_io_num = PIN_VS_SCK, .mosi_io_num = PIN_VS_MOSI, .miso_io_num = PIN_VS_MISO,
                            .quadwp_io_num = -1, .quadhd_io_num = -1};
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_DISABLED), TAG, "spi");
    spi_device_interface_config_t c = {.clock_speed_hz = VS1053_SCI_HZ, .spics_io_num = PIN_VS_XCS, .queue_size = 1};
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI3_HOST, &c, &sci), TAG, "sci");
    c.clock_speed_hz = VS1053_SDI_HZ;
    c.spics_io_num = PIN_VS_XDCS;
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI3_HOST, &c, &sdi), TAG, "sdi");
    if (!vs1053_init(&io)) return ESP_ERR_NOT_FOUND;
    ESP_LOGI(TAG, "VS1053 ready");
    return ESP_OK;
}

void audio_off(void)
{
    off = true;
    vTaskDelay(pdMS_TO_TICKS(150));                 // let the output task park itself
    vs1053_set_volume(0);
    io_reset(true);
}

static void decode_task(void *arg)
{
    int64_t busy = 0, played = 0;
    for (;;) {
        chunk_t *c;
        xQueueReceive(q_free, &c, portMAX_DELAY);
        for (;;) {
            int64_t t0 = esp_timer_get_time();
            audio_lock();
            c->frames = player_decode(pl, c->pcm, &c->tag);
            audio_unlock();
            if (c->frames) {
                busy += esp_timer_get_time() - t0;
                played += c->frames * 1000000LL / c->tag.rate;
                break;
            }
            vTaskDelay(pdMS_TO_TICKS(10));
        }
        if (played > 30000000) {                // the number to watch on real hardware
            ESP_LOGI(TAG, "decode + SD load: %d%% of one core", (int)(busy * 100 / played));
            busy = played = 0;
        }
        xQueueSend(q_full, &c, portMAX_DELAY);
    }
}

// Feeds the chip without a break, sending silence when paused or idle, because
// letting its buffer run dry can click. Writing blocks, which sets the pace.
static void output_task(void *arg)
{
    static const int16_t silence[SILENCE_FRAMES * 2];
    int rate = 44100, volume = -1;
    chunk_t *c = NULL;
    bool ok = vs1053_start(rate);
    for (;;) {
        if (off) { vTaskDelay(portMAX_DELAY); }
        if (!ok) {
            ESP_LOGE(TAG, "VS1053 stopped answering; restarting it");
            vTaskDelay(pdMS_TO_TICKS(200));
            volume = -1;
            ok = vs1053_init(&io) && vs1053_start(rate);
            continue;
        }
        if (volume != pl->volume) ok = vs1053_set_volume(volume = pl->volume);
        if (!c) xQueueReceive(q_full, &c, 0);
        if (c && c->tag.gen != pl->gen) {
            xQueueSend(q_free, &c, portMAX_DELAY);
            c = NULL;
            continue;
        }
        if (!c || pl->state == PLAYER_PAUSED) {
            ok = ok && vs1053_write(silence, SILENCE_FRAMES);
            continue;
        }
        if (c->tag.rate != rate) ok = ok && vs1053_start(rate = c->tag.rate);
        ok = ok && vs1053_write(c->pcm, c->frames);
        audio_lock();
        player_mark_heard(pl, &c->tag);
        audio_unlock();
        xQueueSend(q_free, &c, portMAX_DELAY);
        c = NULL;
    }
}

esp_err_t audio_start(player_t *p)
{
    pl = p;
    q_free = xQueueCreate(CHUNKS, sizeof(chunk_t *));
    q_full = xQueueCreate(CHUNKS, sizeof(chunk_t *));
    int n = 0;
    for (; n < CHUNKS; n++) {
        chunk_t *c = heap_caps_malloc(sizeof *c, MALLOC_CAP_SPIRAM);
        if (!c && n < 6) c = malloc(sizeof *c);         // limp along without PSRAM
        if (!c) break;
        xQueueSend(q_free, &c, 0);
    }
    if (n < 2) return ESP_ERR_NO_MEM;
    // minimp3 keeps about 16 KB of scratch on the stack. It gets a core to itself.
    if (xTaskCreatePinnedToCore(decode_task, "decode", 28 * 1024, NULL, 10, NULL, 1) != pdPASS ||
        xTaskCreatePinnedToCore(output_task, "output", 4096, NULL, 15, NULL, 0) != pdPASS) return ESP_ERR_NO_MEM;
    return ESP_OK;
}
