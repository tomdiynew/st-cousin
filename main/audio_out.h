#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

/* The amplifier: I2S to the MAX98357A (default) or the internal DAC GPIO25 (BOARD_AUDIO_I2S 0, see board.h).
 * Mono 16-bit samples; with I2S the same sample goes to both slots, so it plays whatever the SD_MODE wiring. */
#define AUDIO_OUT_BUF_FRAMES (8 * 480)  // samples the I2S DMA holds: the sound comes out this much later

esp_err_t audio_out_start(int rate);      // first call opens the output and switches the amplifier on
esp_err_t audio_out_set_rate(int rate);   // change the sample rate later
void      audio_out_amp(bool on);         // amplifier on/off (SD pin): off while silent = no hiss
void      audio_out_write(int16_t* pcm, int n);  // blocks until queued (DAC: converts `pcm` in place)
