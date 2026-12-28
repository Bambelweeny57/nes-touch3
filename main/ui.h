// The touch screen: the pad and the menu, and what is where on the LCD
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

esp_err_t ui_init(i2c_master_bus_handle_t bus);         // after display_init
void ui_start(void);                                    // after machine_init
const char *ui_load(const char *path);                  // a game from the card. What is wrong, or NULL
void ui_close_menu(void);
void ui_switch_off(void);                 // as if PWR was held
void ui_tap(int x, int y, int ms);                      // as if a finger touched there
void ui_press(uint32_t buttons, int ms);                // PAD_ bits, BUTTON_MENU: as if real buttons were pressed
const uint16_t *ui_picture(void);                       // a copy of the game's last picture, NES_W x NES_H
void ui_read_lcd(uint16_t *view);                       // all that is on the LCD, VIEW_W x VIEW_H
