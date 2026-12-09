idf_component_register(SRCS "main.c" "modes.c" "lcd.c" "ui.c" "gfx.c" "button.c" "game.c" "net.c" "dance.c" "song.c"
                       INCLUDE_DIRS "."
                       REQUIRES esp_lcd esp_lcd_gc9306 esp_driver_spi esp_driver_gpio esp_timer nvs_flash esp_partition nofrendo esp_wifi esp_netif esp_event esp_http_server app_update esp_app_format esp_driver_dac)
set_source_files_properties(game.c PROPERTIES COMPILE_OPTIONS "-std=gnu11")
