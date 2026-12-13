/*
 * Music for mode 1: the MP3 in the "song" partition (tools/push.sh song / tools/flash_song.sh; mono, e.g. 16 kHz
 * 32 kbps) is decoded with the fixed-point Helix decoder and played in a loop, either
 *  - BOARD_AUDIO_I2S 1 (default, the wiring diagram): 16-bit I2S to a MAX98357A (BCLK 26, LRC 27, DIN 33), the same
 *    sample in both slots; its SD pin on GPIO13 is driven high (low = shut down), or
 *  - BOARD_AUDIO_I2S 0: the internal 8-bit DAC, channel 1 = GPIO25, into a HAA8002D (GPIO13 low = on).
 * The decoder task runs above the render loop, so the animation gives way and the sound does not stutter.
 */
#include "song.h"

#include <math.h>

#include <string.h>

#include "board.h"
#include "audio_out.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_partition.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mp3dec.h"
#include "beeper.h"
#include "settings.h"
#include "lights.h"
#include "netplay.h"

static const char* TAG = "song";

/* Volume, repeat and the gap come from g_set (web page), read live */
static volatile bool s_replay;   // play once more (loop off): long press or the web page
static volatile bool s_stopped;  // stopped by the menu / back key until song_play()
static volatile bool s_quiet = true;  // see song_quiet()
static volatile bool s_has_dec;       // the song task holds its MP3 decoder (~25 KB)

/* quiet, and the decoder handed back while LAN music wants the memory */
bool song_quiet(void) { return s_quiet && !(s_has_dec && netplay_busy()); }

static int16_t        s_pcm[MAX_NSAMP * MAX_NCHAN * MAX_NGRAN];
static const uint8_t* s_mp3;
static int            s_len;

static void song_task(void* arg)
{
    HMP3Decoder dec   = (HMP3Decoder)arg;
    int         rate  = 0;
    int         loops = 0;
    s_has_dec         = true;
    s_quiet           = false;
    while (1) {
        unsigned char* p    = (unsigned char*)s_mp3;
        int            left = s_len;
        while (left > 0 && !s_stopped && !netplay_busy()) {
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
                if (audio_out_start(rate) != ESP_OK) {
                    ESP_LOGE(TAG, "audio output init failed");
                    vTaskDelete(NULL);
                }
                ESP_LOGI(TAG, "%s: MP3 %d Hz, %d ch, %d kbps, %d KB, volume %d%%",
                         BOARD_AUDIO_I2S ? "I2S to MAX98357A (BCLK 26, LRC 27, DIN 33, SD 13 high)" : "DAC GPIO25",
                         fi.samprate, fi.nChans, fi.bitrate / 1000, s_len / 1024, g_set.xmas_vol);
            }
            if (g_audio_hold) {  // an alarm or chime has the amplifier: wait, then take it back
                while (g_audio_hold) {
                    vTaskDelay(pdMS_TO_TICKS(50));
                }
                audio_out_start(rate);
                audio_out_amp(true);
            }
            const int n   = fi.outputSamps / fi.nChans;  // samples per channel
            const int vol = g_set.xmas_vol > 100 ? 100 : g_set.xmas_vol;
            int64_t   sq  = 0;
            for (int i = 0; i < n; i++) {
                const int32_t v = fi.nChans == 2 ? ((int32_t)s_pcm[2 * i] + s_pcm[2 * i + 1]) / 2 : s_pcm[i];
                sq += (int64_t)v * v;
                s_pcm[i] = (int16_t)(v * vol / 100);
            }
            audio_out_write(s_pcm, n);
            /* the write returns once the frame is queued: it is heard after the DMA buffer ahead of it */
            lights_feed((int)sqrtf((float)(sq / (n ? n : 1))),
                        esp_timer_get_time() + (int64_t)AUDIO_OUT_BUF_FRAMES * 1000000 / rate);
        }
        if (s_stopped || netplay_busy()) {  // stopped, or LAN music took over (it starts when s_quiet is set)
            if (rate) {
                memset(s_pcm, 0, sizeof s_pcm);
                audio_out_write(s_pcm, MAX_NSAMP);  // a little silence first: no click
                audio_out_amp(false);
            }
            ESP_LOGI(TAG, "%s", s_stopped ? "stopped" : "quiet: LAN music plays");
            s_quiet = true;
            while (s_stopped || netplay_busy()) {
                if (dec && netplay_busy()) {  // no PSRAM: hand the decoder's memory to the LAN player meanwhile
                    MP3FreeDecoder(dec);
                    dec       = NULL;
                    s_has_dec = false;
                }
                vTaskDelay(pdMS_TO_TICKS(20));
            }
            while (!dec && !(dec = MP3InitDecoder())) {  // the LAN player frees its own when it stops
                vTaskDelay(pdMS_TO_TICKS(200));
            }
            s_has_dec = true;
            s_quiet   = false;
            if (rate) {
                audio_out_start(rate);  // LAN music may have left another rate
            }
            audio_out_amp(true);
            continue;  // from the beginning
        }
        if (rate == 0) {
            ESP_LOGE(TAG, "no playable MP3 frames in the song partition (tools/push.sh song file.mp3)");
            vTaskDelete(NULL);
        }
        ESP_LOGI(TAG, "song played %d times", ++loops);
        s_replay = false;
        // silence, not a stop (no "pop"): the gap, then on and on while repeating is off
        for (int k = rate * g_set.xmas_gap; (k > 0 || (!g_set.xmas_loop && !s_replay)) && !netplay_busy() && !s_stopped; k -= MAX_NSAMP) {
            if (g_audio_hold) {
                while (g_audio_hold) {
                    vTaskDelay(pdMS_TO_TICKS(50));
                }
                audio_out_start(rate);
                k = -2 * rate;  // the amplifier was switched off by the beeper: stays off (silence)
            }
            memset(s_pcm, 0, sizeof s_pcm);
            audio_out_write(s_pcm, MAX_NSAMP);
            if (k < -rate) {
                audio_out_amp(false);  // silent for over a second: amplifier off (no hiss)
            }
        }
        audio_out_amp(true);
    }
}

void song_replay(void)
{
    s_replay = true;
    ESP_LOGI(TAG, "play again");
}

void song_stop(void) { s_stopped = true; }

void song_play(void)
{
    s_stopped = false;
    s_replay  = true;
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
