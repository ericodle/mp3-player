// Wiring for the SparkFun Thing Plus ESP32-S3 (WRL-24408).
// Every header pin is spoken for except TX/RX (43/44), kept for debugging.
#pragma once

// On the board: microSD slot
#define PIN_SD_CLK   38
#define PIN_SD_CMD   34
#define PIN_SD_D0    39
#define PIN_SD_D1    40
#define PIN_SD_D2    47
#define PIN_SD_D3    33
#define PIN_SD_DET   48         // high = card present
#define PIN_PERIPH_EN 45        // 3.3V_P rail: SD card, fuel gauge pull-ups

// I2C: DAC (0x18) and the on-board MAX17048 fuel gauge (0x36)
#define PIN_SDA      8
#define PIN_SCL      9

// TLV320DAC3100 breakout
#define PIN_I2S_BCK  4
#define PIN_I2S_WS   5
#define PIN_I2S_DOUT 6
#define PIN_DAC_RST  7

// 2.0" ST7789 screen
#define PIN_LCD_SCK  12
#define PIN_LCD_MOSI 11
#define PIN_LCD_CS   10
#define PIN_LCD_DC   13
#define PIN_LCD_RST  14
#define PIN_LCD_BL   21

// ANO wheel. COMA and COMB go to GND.
#define PIN_ENC_A    1
#define PIN_ENC_B    2
#define PIN_BTN_CENTER 15       // SW1; also wakes the player from sleep
#define PIN_BTN_DOWN   17       // SW2
#define PIN_BTN_RIGHT  42       // SW3
#define PIN_BTN_UP     16       // SW4
#define PIN_BTN_LEFT   18       // SW5

#define ENC_COUNTS_PER_DETENT 2 // set to 4 if it takes two clicks to move one row
#define ENC_DIRECTION         1 // set to -1 if the wheel scrolls backward
