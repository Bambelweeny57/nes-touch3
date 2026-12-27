#include "profile.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_ipc.h"
#include "driver/gptimer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "riscv/csr.h"

enum { SAMPLES = 20000, EVERY_US = 97 };    // not in step with anything
static uint32_t *samples;
static volatile int count;
static gptimer_handle_t timer;

static bool IRAM_ATTR on_alarm(gptimer_handle_t t, const gptimer_alarm_event_data_t *e, void *arg)
{
    if (count < SAMPLES) samples[count++] = RV_READ_CSR(mepc);
    return false;
}

static void begin(void *arg)        // on the core to be watched: its interrupts go where they are asked for
{
    const gptimer_config_t c = { .clk_src = GPTIMER_CLK_SRC_DEFAULT, .direction = GPTIMER_COUNT_UP, .resolution_hz = 1000000 };
    const gptimer_event_callbacks_t cb = { .on_alarm = on_alarm };
    const gptimer_alarm_config_t alarm = { .alarm_count = EVERY_US, .flags.auto_reload_on_alarm = true };
    if (gptimer_new_timer(&c, &timer) != ESP_OK) return;
    gptimer_register_event_callbacks(timer, &cb, NULL);
    gptimer_set_alarm_action(timer, &alarm);
    gptimer_enable(timer);
}

const uint32_t *profile_take(size_t *bytes)
{
    if (!samples) {
        samples = heap_caps_malloc(SAMPLES * 4, MALLOC_CAP_SPIRAM);
        esp_ipc_call_blocking(1, begin, NULL);
    }
    if (!samples || !timer) return NULL;
    count = 0;
    gptimer_start(timer);
    while (count < SAMPLES) vTaskDelay(pdMS_TO_TICKS(20));
    gptimer_stop(timer);
    *bytes = SAMPLES * 4;
    return samples;
}
