#include "storage.h"
#include "board.h"
#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "sdmmc_cmd.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "storage";
static sdmmc_card_t *card;

static void supply(bool on)
{
    static bool ready;
    if (!ready) {
        ready = true;
        const gpio_config_t cfg = { .pin_bit_mask = 1ull << PIN_SD_POWER, .mode = GPIO_MODE_OUTPUT };
        gpio_config(&cfg);
    }
    gpio_set_level(PIN_SD_POWER, !on);
}

static esp_err_t mount(void)
{
    supply(false);                  // a card that was left half way begins again
    vTaskDelay(pdMS_TO_TICKS(20));
    supply(true);
    vTaskDelay(pdMS_TO_TICKS(20));
    static sd_pwr_ctrl_handle_t power;
    if (!power) {
        const sd_pwr_ctrl_ldo_config_t ldo = { .ldo_chan_id = LDO_SD };
        esp_err_t err = sd_pwr_ctrl_new_on_chip_ldo(&ldo, &power);
        if (err != ESP_OK) return err;
    }
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;
    host.pwr_ctrl_handle = power;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 4;
    slot.clk = PIN_SD_CLK;
    slot.cmd = PIN_SD_CMD;
    slot.d0 = PIN_SD_D0;
    slot.d1 = PIN_SD_D1;
    slot.d2 = PIN_SD_D2;
    slot.d3 = PIN_SD_D3;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    const esp_vfs_fat_sdmmc_mount_config_t fat = { .format_if_mount_failed = false, .max_files = 4 };
    return esp_vfs_fat_sdmmc_mount(STORAGE_ROOT, &host, &slot, &fat, &card);
}

const char *storage_ready(bool *fresh)
{
    *fresh = false;
    if (card) {
        if (sdmmc_get_status(card) == ESP_OK) return NULL;
        esp_vfs_fat_sdcard_unmount(STORAGE_ROOT, card);     // taken out, or changed
        card = NULL;
    }
    esp_err_t err = mount();
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "%s, %llu MB, %d kHz", card->cid.name,
                 (unsigned long long)card->csd.capacity * card->csd.sector_size >> 20, card->real_freq_khz);
        *fresh = true;
        return NULL;
    }
    card = NULL;
    ESP_LOGW(TAG, "no card: %s", esp_err_to_name(err));
    return err == ESP_FAIL ? "The SD card is not FAT32" : "No SD card";
}
