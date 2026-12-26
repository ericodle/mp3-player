#include "board.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_timer.h"
#include "hw.h"
#include "lvgl.h"

#define W 320
#define H 240
#define BUF_BYTES (W * 24 * 2)
// The breakout's level shifter is slow at 3.3 V, and hand-soldered wires don't
// help, so stay well below the panel's limit. A full redraw takes about 60 ms.
#define LCD_CLOCK_HZ (20 * 1000 * 1000)

static const char *TAG = "display";
static esp_lcd_panel_handle_t panel;

static uint32_t tick(void) { return esp_timer_get_time() / 1000; }

static bool flush_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *e, void *disp)
{
    lv_display_flush_ready(disp);
    return false;
}

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    lv_draw_sw_rgb565_swap(px, lv_area_get_size(a));    // panel is big-endian
    esp_lcd_panel_draw_bitmap(panel, a->x1, a->y1, a->x2 + 1, a->y2 + 1, px);
}

esp_err_t display_init(void)
{
    ledc_timer_config_t t = {.speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_10_BIT,
                             .timer_num = LEDC_TIMER_0, .freq_hz = 20000, .clk_cfg = LEDC_AUTO_CLK};
    ESP_RETURN_ON_ERROR(ledc_timer_config(&t), TAG, "ledc");
    ledc_channel_config_t ch = {.gpio_num = PIN_LCD_BL, .speed_mode = LEDC_LOW_SPEED_MODE,
                                .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0, .duty = 0};
    ESP_RETURN_ON_ERROR(ledc_channel_config(&ch), TAG, "ledc");

    spi_bus_config_t bus = {.sclk_io_num = PIN_LCD_SCK, .mosi_io_num = PIN_LCD_MOSI, .miso_io_num = -1,
                            .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = BUF_BYTES};
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "spi");

    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t *disp = lv_display_create(W, H);
    esp_lcd_panel_io_handle_t io;
    esp_lcd_panel_io_spi_config_t ic = {
        .cs_gpio_num = PIN_LCD_CS, .dc_gpio_num = PIN_LCD_DC, .spi_mode = 0, .pclk_hz = LCD_CLOCK_HZ,
        .trans_queue_depth = 4, .lcd_cmd_bits = 8, .lcd_param_bits = 8,
        .on_color_trans_done = flush_done, .user_ctx = disp,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &ic, &io), TAG, "io");
    esp_lcd_panel_dev_config_t pc = {.reset_gpio_num = PIN_LCD_RST, .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
                                     .bits_per_pixel = 16};
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7789(io, &pc, &panel), TAG, "panel");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), TAG, "init");
    esp_lcd_panel_invert_color(panel, true);            // IPS panels are inverted
    esp_lcd_panel_swap_xy(panel, true);                 // landscape
    esp_lcd_panel_mirror(panel, true, false);           // use (false, true) if upside down
    esp_lcd_panel_disp_on_off(panel, true);

    void *b1 = heap_caps_malloc(BUF_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    void *b2 = heap_caps_malloc(BUF_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!b1 || !b2) return ESP_ERR_NO_MEM;
    lv_display_set_flush_cb(disp, flush);
    lv_display_set_buffers(disp, b1, b2, BUF_BYTES, LV_DISPLAY_RENDER_MODE_PARTIAL);
    ui_init();
    return ESP_OK;
}

void display_backlight(int percent)
{
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, percent * 1023 / 100);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
}

void display_off(void)
{
    display_backlight(0);
    esp_lcd_panel_disp_on_off(panel, false);
    esp_lcd_panel_disp_sleep(panel, true);
}
