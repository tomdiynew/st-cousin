idf_component_register(SRCS "main.c" "modes.c" "lcd.c" "ui.c" "gfx.c" "button.c" "net.c" "dance.c" "song.c" "audio_out.c" "settings.c" "wifi.c" "setup_screen.c" "calendar.c" "cal_net.c" "cal_data.c" "clock.c" "alarm.c" "todo.c" "claude.c" "beeper.c" "robot_eyes.c" "logbuf.c" "manual.c" "menu.c" "lights.c" "games.c" "lights_ui.c" "alarm_ui.c" "eyecare.c" "trello.c" "trello_ui.c" "auth.c" "sites.c" "sites_ui.c" "panel.c" "mode_panels.c"
                       INCLUDE_DIRS "."
                       EMBED_TXTFILES "www/index.html"
                       REQUIRES esp_lcd esp_lcd_gc9306 esp_driver_spi esp_driver_gpio esp_timer nvs_flash esp_partition esp_wifi esp_netif esp_event esp_http_server app_update esp_app_format esp_driver_dac esp_driver_i2s esp_http_client led_strip mbedtls)

# short commit for the page footer (re-read when cmake reconfigures; tools/push.sh forces that)
execute_process(COMMAND git rev-parse --short HEAD WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
                OUTPUT_VARIABLE GIT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT GIT_COMMIT)
    set(GIT_COMMIT "unknown")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE GIT_COMMIT="${GIT_COMMIT}")
