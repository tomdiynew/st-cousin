/*
 * ESP32-WROOM-32 dev board (CP2102, 4 MB, no PSRAM) + 1.50" 240x280 FPC-1502401 (GC9306)
 * Pin plan: README "引脚". Avoid GPIO6-11 (flash), GPIO12 (strap: flash voltage), GPIO1/3 (UART0 log).
 */
#pragma once

#include "driver/gpio.h"
#include "driver/spi_master.h"

/* LCD on the VSPI IO_MUX pins (SCLK 18, MOSI 23, CS 5), so 40+ MHz works.   FPC pin */
#define BOARD_LCD_SCLK   GPIO_NUM_18 // 5  LCD_SCL
#define BOARD_LCD_MOSI   GPIO_NUM_23 // 7  LCD_SDA
#define BOARD_LCD_CS     GPIO_NUM_5  // 4  LCD_CS
#define BOARD_LCD_DC     GPIO_NUM_16 // 24 LCD_DC
#define BOARD_LCD_RST    GPIO_NUM_17 // 1  LCD_RES
#define BOARD_LCD_BL     GPIO_NUM_4  // gate of the backlight N-MOSFET (100k pull-down), -1 if LED_K goes to GND
#define BOARD_LCD_BL_ON_LEVEL 1

#define BOARD_LCD_SPI_HOST  SPI3_HOST  // VSPI
#define BOARD_LCD_SPI_HZ    (40 * 1000 * 1000)  // 80 MHz (v0.23.0) made the whole screen flicker (user, 2026-12-13): keep 40

#define BOARD_LCD_H_RES  240
#define BOARD_LCD_V_RES  280
#define BOARD_LCD_X_GAP  0
#define BOARD_LCD_Y_GAP  20

/* The only key: on-board BOOT (GPIO0 -> GND). Strapping pin: held at reset = download mode. */
#define BOARD_BTN              GPIO_NUM_0
#define BOARD_BTN_ACTIVE_LEVEL 0

/* Optional external key (6x6 tact switch to GND), same function as BOOT; -1 if not fitted */
#define BOARD_BTN2             GPIO_NUM_21

/* Front panel keys (6x6 tact switches to GND, internal pull-ups; unwired pins just read "up"). OK = BOARD_BTN2.
 * No strapping pins: left header 32/25, right header 21/19 (GND pin between 21 and 19 on the 38-pin board). */
#define BOARD_BTN_LEFT         GPIO_NUM_32
#define BOARD_BTN_RIGHT        GPIO_NUM_25
#define BOARD_BTN_BACK         GPIO_NUM_19

#define BOARD_LED        GPIO_NUM_2

/* WS2812B strip: DIN through 330 ohm; power from the 5 V rail, not the board pins (README "灯带") */
#define BOARD_LED_STRIP      GPIO_NUM_22
#define BOARD_LED_STRIP_N    48    // pixels fitted (user, 2026-12-13); the web page can change it (g_set.led_n)
#define BOARD_LED_STRIP_MA   1200  // firmware current cap (estimate, 60 mA per white pixel)

/* Audio: BOARD_AUDIO_I2S 1 = MAX98357A on I2S (the wiring diagram), 0 = built-in DAC GPIO25 -> HAA8002D */
#ifndef BOARD_AUDIO_I2S
#define BOARD_AUDIO_I2S 1
#endif
#define BOARD_I2S_BCLK   GPIO_NUM_26
#define BOARD_I2S_LRC    GPIO_NUM_27
#define BOARD_I2S_DIN    GPIO_NUM_33
#define BOARD_AMP_SD     GPIO_NUM_13
#define BOARD_DAC_OUT    GPIO_NUM_25
