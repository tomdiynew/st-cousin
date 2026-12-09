/*
 * Music for mode 1: the MP3 in the "song" partition (tools/push.sh song / tools/flash_song.sh; mono, e.g. 16 kHz
 * 32 kbps) is decoded with the fixed-point Helix decoder and played in a loop on the internal 8-bit DAC, channel 1 =
 * GPIO25, which feeds the HAA8002D amplifier. The decoder task runs above the render loop, so the animation gives
 * way and the sound does not stutter.
 */
#include "song.h"

#include <string.h>

#include "board.h"
#include "driver/dac_continuous.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mp3dec.h"

static const char* TAG = "song";

#define VOLUME 80  // percent
#define GAP_MS 500 // silence between repeats

static dac_continuous_handle_t s_dac;
static int16_t                 s_pcm[MAX_NSAMP * MAX_NCHAN * MAX_NGRAN];
static uint8_t                 s_out[MAX_NSAMP * MAX_NGRAN];
static const uint8_t*          s_mp3;
static int                     s_len;

static esp_err_t dac_start(int rate)
{
    const dac_continuous_config_t cfg = {
        .chan_mask = DAC_CHANNEL_MASK_CH0,  // GPIO25
        .desc_num  = 6,
        .buf_size  = 2048,  // 6 x 2048 samples = 0.77 s at 16 kHz of buffer against render hiccups
        .freq_hz   = (uint32_t)rate,
        .offset    = 0,
        .clk_src   = DAC_DIGI_CLK_SRC_APLL,  // the default clock cannot go below ~20 kHz
        .chan_mode = DAC_CHANNEL_MODE_SIMUL,
    };
    esp_err_t err = dac_continuous_new_channels(&cfg, &s_dac);
    if (err == ESP_OK) {
        err = dac_continuous_enable(s_dac);
    }
    return err;
}

static void play(int n)
{
    size_t loaded;
    dac_continuous_write(s_dac, s_out, n, &loaded, -1);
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
                if (dac_start(rate) != ESP_OK) {
                    ESP_LOGE(TAG, "DAC init failed");
                    vTaskDelete(NULL);
                }
                ESP_LOGI(TAG, "DAC audio on GPIO25: MP3 %d Hz, %d ch, %d kbps, %d KB, volume %d%%", fi.samprate,
                         fi.nChans, fi.bitrate / 1000, s_len / 1024, VOLUME);
            }
            const int n = fi.outputSamps / fi.nChans;  // samples per channel
            for (int i = 0; i < n; i++) {
                const int32_t v = fi.nChans == 2 ? ((int32_t)s_pcm[2 * i] + s_pcm[2 * i + 1]) / 2 : s_pcm[i];
                s_out[i]        = (uint8_t)(128 + (v * VOLUME / 100) / 256);
            }
            play(n);
        }
        if (rate == 0) {
            ESP_LOGE(TAG, "no playable MP3 frames in the song partition (tools/push.sh song file.mp3)");
            vTaskDelete(NULL);
        }
        ESP_LOGI(TAG, "song played %d times", ++loops);
        memset(s_out, 128, sizeof s_out);  // mid-level silence: the amp input never jumps (no "pop")
        for (int k = rate * GAP_MS / 1000; k > 0; k -= (int)sizeof s_out) {
            play(k < (int)sizeof s_out ? k : (int)sizeof s_out);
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
