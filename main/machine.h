// Runs the NES: the task on core 1 that makes its pictures and sound, in time with the sound
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t machine_init(void);
// A new game: a file from heap_caps_malloc, ours from now on. name: tells its region. Says what is wrong, or NULL.
// save: where its battery memory is kept, or "". Waits until it has begun
const char *machine_insert(uint8_t *file, size_t size, const char *name, const char *save);
void machine_reset(void);
void machine_pause(bool on);
void machine_set_pad(uint32_t buttons);         // PAD_ bits of nes.h
void machine_set_gun(bool in, bool trigger, int x, int y);  // in: there is one. x, y: in the picture, -1: beside it
void machine_save(void);                        // the battery memory to the card, if it has changed
// The picture was late by so many microseconds for the LCD (or early: < 0). The game is drawn into step with it, slowly
void machine_in_step(int late);
bool machine_pal(void);
const char *machine_speed(void);                // for the speed readout
// The newest picture, NES_W x NES_H, RGB565: it stays as it is until the next call. new: not seen before.
// Waits for one, but not longer than ms
const uint16_t *machine_picture(int ms, bool *new);
