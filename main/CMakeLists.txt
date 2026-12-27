idf_component_register(SRCS "main.c" "machine.c" "ui.c" "menu.c" "gfx.c" "settings.c" "files.c" "controls.c" "buttons.c" "link.c" "profile.c"
                            "display.c" "audio.c" "touch.c" "storage.c" "battery.c"
                       INCLUDE_DIRS "."
                       REQUIRES nes esp_lcd esp_driver_spi esp_driver_ledc esp_driver_ppa esp_driver_i2c esp_driver_i2s
                                esp_driver_gpio esp_driver_gptimer esp_driver_uart esp_driver_sdmmc sdmmc fatfs esp_timer esp_psram esp_mm
                       EMBED_FILES "font.bin" "logo.bin")
