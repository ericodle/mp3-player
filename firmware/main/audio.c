// Decoding runs about 0.7 s ahead of playback, so a slow SD read never causes
// a dropout. Each chunk carries the player's generation number; after a skip
// or seek the number changes and leftover chunks are thrown away at once.
#include "board.h"
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "hw.h"

#define CHUNKS 28

typedef struct { audio_tag_t tag; int frames; int16_t pcm[MP3_MAX_FRAMES * 2]; } chunk_t;

static const char *TAG = "audio";
static i2s_chan_handle_t tx;
static QueueHandle_t q_free, q_full;
static SemaphoreHandle_t mtx;
static player_t *pl;

void audio_lock(void) { xSemaphoreTake(mtx, portMAX_DELAY); }
void audio_unlock(void) { xSemaphoreGive(mtx); }

esp_err_t audio_init(void)
{
    mtx = xSemaphoreCreateMutex();
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.dma_desc_num = 6;
    cc.dma_frame_num = 480;
    cc.auto_clear = true;                       // silence when nothing is queued
    ESP_RETURN_ON_ERROR(i2s_new_channel(&cc, &tx, NULL), TAG, "channel");
    i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(44100),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {.mclk = I2S_GPIO_UNUSED, .bclk = PIN_I2S_BCK, .ws = PIN_I2S_WS,
                     .dout = PIN_I2S_DOUT, .din = I2S_GPIO_UNUSED},
    };
    // 32 clocks per slot: the DAC's PLL needs a bit clock of 64 x sample rate.
    sc.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(tx, &sc), TAG, "std mode");
    return i2s_channel_enable(tx);
}

static void set_rate(int hz)
{
    dac_mute(true);
    i2s_channel_disable(tx);
    i2s_std_clk_config_t clk = I2S_STD_CLK_DEFAULT_CONFIG(hz);
    ESP_ERROR_CHECK_WITHOUT_ABORT(i2s_channel_reconfig_std_clock(tx, &clk));
    i2s_channel_enable(tx);
    if (dac_set_rate(hz) != ESP_OK) ESP_LOGW(TAG, "DAC rejected %d Hz", hz);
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

static void output_task(void *arg)
{
    int rate = 44100, volume = -1;
    for (;;) {
        chunk_t *c;
        bool got = xQueueReceive(q_full, &c, pdMS_TO_TICKS(50));
        // Hold the chunk while paused, unless a skip makes it stale.
        while (got && pl->state == PLAYER_PAUSED && c->tag.gen == pl->gen) vTaskDelay(pdMS_TO_TICKS(10));
        if (got && c->tag.gen == pl->gen) {
            if (c->tag.rate != rate) {
                rate = c->tag.rate;
                set_rate(rate);
                volume = -1;
            }
            if (volume != pl->volume) dac_set_volume(volume = pl->volume);
            size_t n;
            i2s_channel_write(tx, c->pcm, c->frames * 4, &n, portMAX_DELAY);
            audio_lock();
            player_mark_heard(pl, &c->tag);
            audio_unlock();
        }
        if (got) xQueueSend(q_free, &c, portMAX_DELAY);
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
    // minimp3 keeps about 16 KB of scratch on the stack.
    if (xTaskCreatePinnedToCore(decode_task, "decode", 28 * 1024, NULL, 10, NULL, 1) != pdPASS ||
        xTaskCreatePinnedToCore(output_task, "output", 4096, NULL, 15, NULL, 1) != pdPASS) return ESP_ERR_NO_MEM;
    return ESP_OK;
}
