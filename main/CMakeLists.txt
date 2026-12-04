idf_component_register(SRCS "main.c" "modes.c" "lcd.c" "ui.c" "gfx.c" "button.c" "zh.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_lcd esp_lcd_gc9306 esp_driver_spi esp_driver_gpio esp_timer nvs_flash)
