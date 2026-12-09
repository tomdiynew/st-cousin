/* See audio_out.h */
#include "audio_out.h"

#include "board.h"
#include "driver/dac_continuous.h"
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "freertos/FreeRTOS.h"

#if BOARD_AUDIO_I2S
static i2s_chan_handle_t s_i2s;
#else
static dac_continuous_handle_t s_dac;
static int                     s_rate;
#endif

static bool s_amp_on;

void audio_out_amp(bool on)
{
    if (on != s_amp_on) {
        s_amp_on = on;
        gpio_set_level(BOARD_AMP_SD, BOARD_AUDIO_I2S ? on : !on);  // MAX98357A: high = on; HAA8002D: low = on
    }
}

static void amp_enable(void)
{
    gpio_reset_pin(BOARD_AMP_SD);
    gpio_set_direction(BOARD_AMP_SD, GPIO_MODE_OUTPUT);
    s_amp_on = false;
    audio_out_amp(true);
}

static bool s_started;

esp_err_t audio_out_start(int rate)
{
    if (s_started) {
        return audio_out_set_rate(rate);  // already open (song and beeps share it): only the rate changes
    }
    s_started = true;
#if BOARD_AUDIO_I2S
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.auto_clear        = true;  // underrun = silence, not a repeated buffer
    cc.dma_desc_num      = 8;  // ~90 ms at 44.1 kHz: rides over Bluetooth packet gaps
    cc.dma_frame_num     = 480;
    esp_err_t err        = i2s_new_channel(&cc, &s_i2s, NULL);
    if (err != ESP_OK) {
        return err;
    }
    i2s_std_config_t sc = {
        .clk_cfg  = I2S_STD_CLK_DEFAULT_CONFIG((uint32_t)rate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO),
        .gpio_cfg = {.mclk = I2S_GPIO_UNUSED, .bclk = BOARD_I2S_BCLK, .ws = BOARD_I2S_LRC, .dout = BOARD_I2S_DIN,
                     .din = I2S_GPIO_UNUSED},
    };
    sc.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;
    sc.clk_cfg.clk_src    = I2S_CLK_SRC_APLL;  // exact 44.1/48/16 kHz; the default 160 MHz PLL divides with a fraction (jitter)
    err                   = i2s_channel_init_std_mode(s_i2s, &sc);
    if (err == ESP_OK) {
        err = i2s_channel_enable(s_i2s);
    }
#else
    const dac_continuous_config_t cfg = {
        .chan_mask = DAC_CHANNEL_MASK_CH0,  // GPIO25
        .desc_num  = 6,
        .buf_size  = 2048,
        .freq_hz   = (uint32_t)rate,
        .offset    = 0,
        .clk_src   = DAC_DIGI_CLK_SRC_APLL,  // the default clock cannot go below ~20 kHz
        .chan_mode = DAC_CHANNEL_MODE_SIMUL,
    };
    esp_err_t err = dac_continuous_new_channels(&cfg, &s_dac);
    if (err == ESP_OK) {
        err = dac_continuous_enable(s_dac);
    }
    s_rate = rate;
#endif
    if (err == ESP_OK) {
        amp_enable();
    }
    return err;
}

esp_err_t audio_out_set_rate(int rate)
{
#if BOARD_AUDIO_I2S
    i2s_channel_disable(s_i2s);
    i2s_std_clk_config_t clk = I2S_STD_CLK_DEFAULT_CONFIG((uint32_t)rate);
    clk.clk_src              = I2S_CLK_SRC_APLL;
    esp_err_t                  err = i2s_channel_reconfig_std_clock(s_i2s, &clk);
    i2s_channel_enable(s_i2s);
    return err;
#else
    if (rate == s_rate) {
        return ESP_OK;
    }
    dac_continuous_disable(s_dac);
    dac_continuous_del_channels(s_dac);
    s_dac = NULL;
    return audio_out_start(rate);
#endif
}

void audio_out_write(int16_t* pcm, int n)
{
    size_t done;
#if BOARD_AUDIO_I2S
    i2s_channel_write(s_i2s, pcm, n * sizeof(int16_t), &done, portMAX_DELAY);
#else
    uint8_t* out = (uint8_t*)pcm;  // 8-bit samples, written over the start of the same buffer
    for (int i = 0; i < n; i++) {
        out[i] = (uint8_t)(128 + pcm[i] / 256);
    }
    dac_continuous_write(s_dac, out, n, &done, -1);
#endif
}
