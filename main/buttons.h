// Real buttons, wired from pins of the header to GND
#pragma once
#include <stdint.h>

#define BUTTON_MENU 0x1000              // next to the PAD_ bits of nes.h

void buttons_init(void);
uint32_t buttons_read(void);            // which are down. To be called every few ms
const char *buttons_test(int pin, int ms);  // as if a wire went from this pin to GND. What is wrong, or NULL
