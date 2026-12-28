#include "machine.h"
#include "audio.h"
#include "nes.h"
#include "settings.h"
#include <stdio.h>
#include <string.h>
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "machine";
// Three pictures: one on show, the newest, and one to draw in. So the game never waits for the LCD
static uint16_t *pictures[3];
static int showing = 0, newest = 1, drawing = 2;
static bool fresh;                      // the newest has not been on show
static SemaphoreHandle_t picture_ready, taken, tick;
static esp_timer_handle_t timer;
static volatile bool paused, asleep, reset, running;
static volatile uint32_t pad, pad_since;
static struct { bool in, trigger; int x, y; } gun;
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static char speed[48];

static struct { uint8_t *file; size_t size; char name[128], save[300]; const char *problem; volatile bool there; } next;
static char save_path[300];
static uint8_t *old_file;

static void load_save(void)
{
    FILE *f = save_path[0] && nes.battery ? fopen(save_path, "rb") : NULL;
    if (!f) return;
    const size_t n = fread(nes.battery, 1, nes.battery_size, f);
    fclose(f);
    ESP_LOGI(TAG, "%s: %u bytes", save_path, (unsigned)n);
}

void machine_save(void)
{
    if (!running || !nes.battery || !nes.battery_dirty || !save_path[0]) return;
    nes.battery_dirty = false;
    FILE *f = fopen(save_path, "wb");
    const bool good = f && fwrite(nes.battery, 1, nes.battery_size, f) == (size_t)nes.battery_size;
    if (f) fclose(f);
    ESP_LOGI(TAG, "%s %s", save_path, good ? "saved" : "NOT saved");
}

static void change_game(void)
{
    machine_save();
    next.problem = nes_insert(next.file, next.size, setting(SET_REGION), next.name);
    if (next.problem) {                 // the old one may be half gone: nothing runs now
        running = false;
        free(next.file);
    } else {
        strcpy(save_path, next.save);
        load_save();
        free(old_file);
        old_file = next.file;
        running = true;
        ESP_LOGI(TAG, "%s: mapper %d, %u KB, %s%s", next.name, nes.mapper, (unsigned)next.size / 1024, nes.pal ? "PAL" : "NTSC", nes.battery ? ", saves" : "");
    }
    next.there = false;
    xSemaphoreGive(taken);
}

static void on_tick(void *arg) { xSemaphoreGive(tick); }

// The game goes as fast as the LCD refreshes, some 0.02% off the NES: then no picture tears, none is shown twice
// and none is left out. The sound is made to fit: so many samples a frame that the queue keeps its length. That also
// makes up for the sound chip's clock, which is 0.07% fast
static volatile int late;
static volatile bool late_known;

void machine_in_step(int us) { late = us; late_known = true; }

static void keep_time(double *due, double *period)
{
    enum { WANTED = 1600 };             // samples ahead, just after a frame's have been added: 33 ms
    const double nominal = 1e6 / nes_hz(), now = esp_timer_get_time();
    if (!*period) *period = nominal;
    if (late_known) {
        late_known = false;
        *due -= late * 0.03;
        *period -= late * 0.0003;
        if (*period < nominal * 0.985) *period = nominal * 0.985;
        if (*period > nominal * 1.015) *period = nominal * 1.015;
    }
    double off = (WANTED - audio_queued()) / (double)WANTED;
    off = off > 1 ? 1 : off < -1 ? -1 : off;
    nes_sound_rate((int)(AUDIO_RATE * (*period / nominal) * (1 + off * 0.01) + 0.5));
    *due += *period;
    if (*due < now - 30000 || *due > now + 100000) *due = now;      // too late to catch up, or just begun
    if (*due - now < 100) return;
    xSemaphoreTake(tick, 0);
    esp_timer_start_once(timer, (uint64_t)(*due - now));
    xSemaphoreTake(tick, pdMS_TO_TICKS(200));
}

static void picture_done(void)
{
    portENTER_CRITICAL(&lock);
    const int old = newest;
    newest = drawing;
    drawing = old;
    fresh = true;
    portEXIT_CRITICAL(&lock);
    xSemaphoreGive(picture_ready);
}

const uint16_t *machine_picture(int ms, bool *new)
{
    xSemaphoreTake(picture_ready, pdMS_TO_TICKS(ms));
    portENTER_CRITICAL(&lock);
    if ((*new = fresh)) {
        const int old = showing;
        showing = newest;
        newest = old;
        fresh = false;
    }
    portEXIT_CRITICAL(&lock);
    return pictures[showing];
}

static void machine_task(void *arg)
{
    double due = 0, period = 0;
    uint32_t total = 0, longest = 0, frames = 0;
    int64_t from = 0;
    for (;;) {
        if (next.there) {
            audio_pause();
            change_game();
            period = 0;
        }
        if (paused || !running) {
            asleep = true;
            audio_pause();
            vTaskDelay(pdMS_TO_TICKS(5));
            frames = total = longest = 0;
            continue;
        }
        asleep = false;
        if (reset) {
            reset = false;
            nes_reset();
        }
        if (!frames) from = esp_timer_get_time();
        portENTER_CRITICAL(&lock);
        nes.pad[0] = pad | pad_since;   // also what was only touched between two frames
        pad_since = 0;
        nes.gun = gun.in;
        nes.gun_trigger = gun.trigger;
        nes.gun_x = gun.x;
        nes.gun_y = gun.y;
        portEXIT_CRITICAL(&lock);

        const int64_t t = esp_timer_get_time();
        nes_frame(pictures[drawing]);
        const uint32_t us = esp_timer_get_time() - t;
        picture_done();
        audio_write(nes.sound, nes.sound_n);
        keep_time(&due, &period);

        total += us;
        if (us > longest) longest = us;
        if (++frames == 300) {
            const double hz = frames * 1e6 / (double)(esp_timer_get_time() - from);
            snprintf(speed, sizeof speed, "%.2f Hz, CPU %d%%", hz, (int)(total / frames * nes_hz() / 1e4));
            ESP_LOGI(TAG, "%.3f Hz; %lu us a frame, longest %lu; %d us late for the LCD; %d samples ahead, %lu sound gaps%s", hz, (unsigned long)(total / frames),
                     (unsigned long)longest, late, audio_queued(), (unsigned long)audio_gaps(), nes.jammed ? "; the game has crashed" : "");
            total = longest = frames = 0;
        }
    }
}

// ---- From the others

const char *machine_insert(uint8_t *file, size_t size, const char *name, const char *save)
{
    next.file = file;
    next.size = size;
    snprintf(next.name, sizeof next.name, "%s", name);
    snprintf(next.save, sizeof next.save, "%s", save);
    xSemaphoreTake(taken, 0);
    next.there = true;
    xSemaphoreTake(taken, portMAX_DELAY);
    return next.problem;
}

void machine_reset(void) { reset = true; }
void machine_pause(bool on) { paused = on; }
bool machine_pal(void) { return nes.pal; }
const char *machine_speed(void) { return speed; }

void machine_set_pad(uint32_t buttons)
{
    portENTER_CRITICAL(&lock);
    pad = buttons;
    pad_since |= buttons;
    portEXIT_CRITICAL(&lock);
}

void machine_set_gun(bool in, bool trigger, int x, int y)
{
    portENTER_CRITICAL(&lock);
    gun.in = in;
    gun.trigger = trigger;
    gun.x = x;
    gun.y = y;
    portEXIT_CRITICAL(&lock);
}

esp_err_t machine_init(void)
{
    const nes_memory_t m = { heap_caps_aligned_calloc(16, 1, NES_WRAM, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
                             heap_caps_aligned_calloc(16, 1, 0x10000, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) };
    ESP_RETURN_ON_FALSE(m.wram && m.vram, ESP_ERR_NO_MEM, TAG, "memory");
    for (int i = 0; i < 3; i++) {
        pictures[i] = heap_caps_aligned_calloc(128, 1, NES_W * NES_H * 2, MALLOC_CAP_SPIRAM);
        ESP_RETURN_ON_FALSE(pictures[i], ESP_ERR_NO_MEM, TAG, "pictures");
    }
    picture_ready = xSemaphoreCreateBinary();
    taken = xSemaphoreCreateBinary();
    tick = xSemaphoreCreateBinary();
    const esp_timer_create_args_t t = { .callback = on_tick, .name = "frame" };
    ESP_RETURN_ON_ERROR(esp_timer_create(&t, &timer), TAG, "timer");
    nes_init(&m);
    nes_sound_rate(AUDIO_RATE);
    ESP_LOGI(TAG, "internal RAM left: %u, largest %u", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    return xTaskCreatePinnedToCore(machine_task, "machine", 8192, NULL, 5, NULL, 1) ? ESP_OK : ESP_ERR_NO_MEM;
}
