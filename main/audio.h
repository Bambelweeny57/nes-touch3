// Sound: 48 kHz to the ES8311 and the amplifier
#pragma once
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

#define AUDIO_RATE 48000

esp_err_t audio_init(i2c_master_bus_handle_t bus);
void audio_write(const int16_t *samples, int n);    // mono
int audio_queued(void);                             // samples not played yet
void audio_pause(void);                             // running dry from now on is not a mistake
void audio_set_volume(int v);                       // 0 to 10
uint32_t audio_gaps(void);
