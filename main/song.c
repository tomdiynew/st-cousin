/*
 * Music for mode 1: the MP3 in the "song" partition (tools/push.sh song / tools/flash_song.sh; mono, e.g. 16 kHz
 * 32 kbps) is decoded with the fixed-point Helix decoder and played in a loop, either
 *  - BOARD_AUDIO_I2S 1 (default, the wiring diagram): 16-bit I2S to a MAX98357A (BCLK 26, LRC 27, DIN 33), the same
 *    sample in both slots; its SD pin on GPIO13 is driven high (low = shut down), or
 *  - BOARD_AUDIO_I2S 0: the internal 8-bit DAC, channel 1 = GPIO25, into a HAA8002D (GPIO13 low = on).
 * The decoder task runs above the render loop, so the animation gives way and the sound does not stutter.
 */
#include "song.h"

#include <string.h>

#include "board.h"
#include "driver/dac_continuous.h"
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mp3dec.h"

static const char* TAG = "song";

#define VOLUME 60  // percent (MAX98357A at 9 dB is loud on a 4 ohm speaker)
#define GAP_MS 500 // silence between repeats

#if BOARD_AUDIO_I2S
static i2s_chan_handle_t s_i2s;
#else
static dac_continuous_handle_t s_dac;
static uint8_t                 s_out[MAX_NSAMP * MAX_NGRAN];  // 8-bit samples
#endif
static int16_t        s_pcm[MAX_NSAMP * MAX_NCHAN * MAX_NGRAN];
static const uint8_t*          s_mp3;
static int                     s_len;

static void amp_enable(void)
{
    gpio_reset_pin(BOARD_AMP_SD);
    gpio_set_direction(BOARD_AMP_SD, GPIO_MODE_OUTPUT);
    gpio_set_level(BOARD_AMP_SD, BOARD_AUDIO_I2S ? 1 : 0);  // MAX98357A: high = on; HAA8002D: low = on
}

static esp_err_t out_start(int rate)
{
#if BOARD_AUDIO_I2S
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.auto_clear        = true;  // underrun = silence, not a repeated buffer
    cc.dma_desc_num      = 6;
    cc.dma_frame_num     = 480;  // 6 x 480 frames = 180 ms at 16 kHz of buffer against render hiccups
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
    sc.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;  // mono sample in left and right: works with any SD_MODE wiring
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
#endif
    if (err == ESP_OK) {
        amp_enable();
    }
    return err;
}

/* n mono samples from s_pcm (already scaled) */
static void out_write(int n)
{
    size_t done;
#if BOARD_AUDIO_I2S
    i2s_channel_write(s_i2s, s_pcm, n * sizeof(int16_t), &done, portMAX_DELAY);
#else
    for (int i = 0; i < n; i++) {
        s_out[i] = (uint8_t)(128 + s_pcm[i] / 256);
    }
    dac_continuous_write(s_dac, s_out, n, &done, -1);
#endif
}

static void song_task(void* arg)
{
    HMP3Decoder dec   = (HMP3Decoder)arg;
    int         rate  = 0;
    int         loops = 0;
    while (1) {
        unsigned char* p    = (unsigned char*)s_mp3;
        int            left = s_len;
        while (left > 0) {
            const int off = MP3FindSyncWord(p, left);
            if (off < 0) {
                break;
            }
            p += off;
            left -= off;
            const int err = MP3Decode(dec, &p, &left, s_pcm, 0);
            if (err == ERR_MP3_MAINDATA_UNDERFLOW) {
                continue;  // normal for the first frames (bit reservoir)
            }
            if (err != ERR_MP3_NONE) {
                p++;  // skip the bad sync and look for the next frame
                left--;
                continue;
            }
            MP3FrameInfo fi;
            MP3GetLastFrameInfo(dec, &fi);
            if (rate == 0) {
                rate = fi.samprate;
                if (out_start(rate) != ESP_OK) {
                    ESP_LOGE(TAG, "audio output init failed");
                    vTaskDelete(NULL);
                }
                ESP_LOGI(TAG, "%s: MP3 %d Hz, %d ch, %d kbps, %d KB, volume %d%%",
                         BOARD_AUDIO_I2S ? "I2S to MAX98357A (BCLK 26, LRC 27, DIN 33, SD 13 high)" : "DAC GPIO25",
                         fi.samprate, fi.nChans, fi.bitrate / 1000, s_len / 1024, VOLUME);
            }
            const int n = fi.outputSamps / fi.nChans;  // samples per channel
            for (int i = 0; i < n; i++) {
                const int32_t v = fi.nChans == 2 ? ((int32_t)s_pcm[2 * i] + s_pcm[2 * i + 1]) / 2 : s_pcm[i];
                s_pcm[i]        = (int16_t)(v * VOLUME / 100);
            }
            out_write(n);
        }
        if (rate == 0) {
            ESP_LOGE(TAG, "no playable MP3 frames in the song partition (tools/push.sh song file.mp3)");
            vTaskDelete(NULL);
        }
        ESP_LOGI(TAG, "song played %d times", ++loops);
        memset(s_pcm, 0, sizeof s_pcm);  // silence instead of stopping: the amp input never jumps (no "pop")
        for (int k = rate * GAP_MS / 1000; k > 0; k -= MAX_NSAMP) {
            out_write(k < MAX_NSAMP ? k : MAX_NSAMP);
        }
    }
}

void song_start(void)
{
    const esp_partition_t* part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "song");
    esp_partition_mmap_handle_t h;
    const void*                 map;
    if (!part || esp_partition_mmap(part, 0, part->size, ESP_PARTITION_MMAP_DATA, &map, &h) != ESP_OK) {
        ESP_LOGE(TAG, "no song partition");
        return;
    }
    s_mp3 = map;
    s_len = (int)part->size;
    while (s_len > 0 && s_mp3[s_len - 1] == 0xFF) {  // the erased rest of the partition
        s_len--;
    }
    if (s_len < 1000) {
        ESP_LOGE(TAG, "song partition is empty (tools/push.sh song file.mp3)");
        return;
    }
    HMP3Decoder dec = MP3InitDecoder();
    if (!dec) {
        ESP_LOGE(TAG, "no memory for the MP3 decoder");
        return;
    }
    xTaskCreatePinnedToCore(song_task, "song", 4096, dec, 6, NULL, 0);
}
