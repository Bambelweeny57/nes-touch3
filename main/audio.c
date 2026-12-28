#include "audio.h"
#include "board.h"
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BUFFERS         12
#define BUFFER_FRAMES   240         // 5 ms each: 60 ms in all
#define SPARE           960         // queued ahead at the start: 20 ms
#define LOW             240         // less than this left: run dry, or about to

static const char *TAG = "audio";
static i2c_master_dev_handle_t codec;
static i2s_chan_handle_t tx;
static volatile uint32_t sent;
static uint32_t written, dry;
static bool playing;

static bool IRAM_ATTR on_sent(i2s_chan_handle_t handle, i2s_event_data_t *event, void *ctx)
{
    sent += BUFFER_FRAMES;
    return false;
}

static esp_err_t codec_write(uint8_t reg, uint8_t v)
{
    const uint8_t b[2] = { reg, v };
    return i2c_master_transmit(codec, b, 2, 50);
}

// The DAC only, as a slave, clocked by MCLK = 256 x 48 kHz, 16-bit I2S
static esp_err_t codec_init(void)
{
    static const uint8_t setup[][2] = {
        { 0x00, 0x1f }, { 0x00, 0x00 }, { 0x00, 0x80 },         // reset, then on
        { 0x01, 0x3f },                                         // all clocks on, from MCLK
        { 0x02, 0x00 }, { 0x03, 0x10 }, { 0x04, 0x10 }, { 0x05, 0x00 }, { 0x06, 0x03 }, { 0x07, 0x00 }, { 0x08, 0xff },
        { 0x09, 0x0c }, { 0x0a, 0x0c },                         // I2S, 16 bits
        { 0x0d, 0x01 }, { 0x0e, 0x02 }, { 0x12, 0x00 }, { 0x13, 0x10 }, { 0x1c, 0x6a }, { 0x37, 0x08 },
        { 0x32, 0xbf },                                         // 0 dB
    };
    for (int i = 0; i < (int)(sizeof setup / sizeof *setup); i++) {
        ESP_RETURN_ON_ERROR(codec_write(setup[i][0], setup[i][1]), TAG, "ES8311");
        if (i < 2) vTaskDelay(pdMS_TO_TICKS(20));
    }
    return ESP_OK;
}

esp_err_t audio_init(i2c_master_bus_handle_t bus)
{
    const gpio_config_t amp = { .pin_bit_mask = 1ull << PIN_AMPLIFIER, .mode = GPIO_MODE_OUTPUT };
    ESP_RETURN_ON_ERROR(gpio_config(&amp), TAG, "amplifier");
    gpio_set_level(PIN_AMPLIFIER, 0);

    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.dma_desc_num = BUFFERS;
    chan.dma_frame_num = BUFFER_FRAMES;
    chan.auto_clear = true;         // silence, not a repeating buffer, if we are late
    ESP_RETURN_ON_ERROR(i2s_new_channel(&chan, &tx, NULL), TAG, "channel");
    const i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = { .mclk = PIN_I2S_MCLK, .bclk = PIN_I2S_BCLK, .ws = PIN_I2S_WS, .dout = PIN_I2S_DOUT, .din = I2S_GPIO_UNUSED },
    };
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(tx, &std), TAG, "std mode");
    const i2s_event_callbacks_t cbs = { .on_sent = on_sent };
    ESP_RETURN_ON_ERROR(i2s_channel_register_event_callback(tx, &cbs, NULL), TAG, "callback");
    ESP_RETURN_ON_ERROR(i2s_channel_enable(tx), TAG, "enable");

    const i2c_device_config_t dev = { .dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = 0x18, .scl_speed_hz = 100000 };
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &dev, &codec), TAG, "add");
    ESP_RETURN_ON_ERROR(codec_init(), TAG, "codec");
    gpio_set_level(PIN_AMPLIFIER, 1);
    return ESP_OK;
}

static void queue(const int16_t *samples, int n)        // samples NULL: silence
{
    static int16_t both[2 * 240];                       // the same for left and right
    while (n > 0) {
        const int now = n < 240 ? n : 240;
        size_t done = 0;
        for (int i = 0; i < now; i++) both[2 * i] = both[2 * i + 1] = samples ? samples[i] : 0;
        i2s_channel_write(tx, both, now * 4, &done, 20);
        written += now;
        if (samples) samples += now;
        n -= now;
    }
}

void audio_write(const int16_t *samples, int n)
{
    if (!tx) return;
    int32_t left = written - sent;
    if (left < LOW) {
        if (left < 0) { left = 0; written = sent; }     // it has been playing silence by itself
        if (playing) dry++;
        playing = true;
        queue(NULL, SPARE - left);      // only what is missing: more would fill the queue, and hold up the game
    }
    queue(samples, n);
}

// In the codec: half a decibel a step. 10 is 0 dB, each step down 3 dB, and 0 is silence
void audio_set_volume(int v) { if (codec) codec_write(0x32, v <= 0 ? 0 : 0xbf - (10 - v) * 6); }
void audio_pause(void) { playing = false; }
int audio_queued(void) { return (int32_t)(written - sent); }
uint32_t audio_gaps(void) { return dry; }
