// Waveshare ESP32-P4-WIFI6-Touch-LCD-3.5
#pragma once

// LCD: ST7796, SPI with one data line. As the panel is: portrait
#define LCD_W           320
#define LCD_H           480
#define PIN_LCD_MOSI    20
#define PIN_LCD_SCLK    21
#define PIN_LCD_MISO    22
#define PIN_LCD_CS      23
#define PIN_LCD_DC      26
#define PIN_LCD_RST     27
#define PIN_BACKLIGHT   28          // high = on

// I2C: touch (FT6336, perhaps GT911), sound (ES8311 at 0x18), power (AXP2101 at 0x34)
#define PIN_I2C_SDA     7
#define PIN_I2C_SCL     8
#define PIN_TOUCH_RST   29
#define PIN_POWER_KEY   49          // PWR, by a transistor

#define PIN_I2S_MCLK    13
#define PIN_I2S_BCLK    12
#define PIN_I2S_WS      10
#define PIN_I2S_DOUT    9
#define PIN_AMPLIFIER   53          // high = on

// microSD, SDMMC slot 0
#define PIN_SD_POWER    45          // low = on
#define LDO_SD          4           // the card's I/O
#define PIN_SD_CLK      43
#define PIN_SD_CMD      44
#define PIN_SD_D0       39
#define PIN_SD_D1       40
#define PIN_SD_D2       41
#define PIN_SD_D3       42

// Real buttons, each from its pin of the header J6 to GND (the chip pulls the pins up). Eight are in a row, pins 9 to 23, with
// GND at 3 and 31. Free as well: 52. Not for buttons: 34-36 (start-up, BOOT), 46-48 (on the SD card's supply), and pin 12 is VBAT
#define PIN_BUTTON_UP       2       // pin 9
#define PIN_BUTTON_DOWN     3       // 11
#define PIN_BUTTON_LEFT     4       // 13
#define PIN_BUTTON_RIGHT    5       // 15
#define PIN_BUTTON_SELECT   30      // 17
#define PIN_BUTTON_START    31      // 19
#define PIN_BUTTON_B        32      // 21
#define PIN_BUTTON_A        33      // 23
#define PIN_BUTTON_MENU     51      // 20
