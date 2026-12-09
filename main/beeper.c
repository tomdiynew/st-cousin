/* See beeper.h. Tones are synthesised at 16 kHz: sine notes with a short fade in/out (no clicks). */
#include "beeper.h"

#include <math.h>
#include <string.h>

#include "audio_out.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define RATE 16000
#define BLK  320  // 20 ms

volatile bool        g_audio_hold;
static volatile int  s_kind = -1, s_vol;
static volatile bool s_stop;
static TaskHandle_t  s_task;
static int16_t       s_pcm[BLK];

typedef struct {
    short f;   // Hz, 0 = rest
    short ms;
} note_t;

/* alarm: the Nokia tune (from Tarrega's Gran Vals; RTTTL d=4,o=5,b=225: 8e6,8d6,f#,g#,8c#6,8b,d,e,8b,8a,c#,e,2a),
 * a pause, again (louder over the first 30 s); chimes: two or three notes */
#define E8 133
#define Q4 267
static const note_t ALARM[]  = {{1319, E8}, {1175, E8}, {740, Q4}, {831, Q4}, {1109, E8}, {988, E8}, {587, Q4},
                                {659, Q4},  {988, E8},  {880, E8}, {554, Q4}, {659, Q4}, {880, 2 * Q4}, {0, 1000}};
static const note_t ATTN[]   = {{1319, 120}, {0, 40}, {1760, 220}};
static const note_t DONE_N[] = {{1047, 110}, {1319, 110}, {1568, 220}};

static void play(const note_t* n, int count, float gain)
{
    static float ph;
    for (int i = 0; i < count && !s_stop; i++) {
        const int total = RATE * n[i].ms / 1000;
        for (int done = 0; done < total && !s_stop; done += BLK) {
            for (int k = 0; k < BLK; k++) {
                const int   t   = done + k;
                const int   end = total - RATE * 18 / 1000;  // 18 ms gap before the next note
                const float env = t < 160 ? t / 160.f : t >= end ? 0.f : end - t < 160 ? (end - t) / 160.f : 1.f;
                float       v   = 0;
                if (n[i].f && t < total) {
                    ph += 2 * (float)M_PI * n[i].f / RATE;
                    if (ph > 2 * (float)M_PI) {
                        ph -= 2 * (float)M_PI;
                    }
                    // a little 2nd + 3rd harmonic: brighter, closer to a phone buzzer than a pure sine
                    v = (sinf(ph) + 0.3f * sinf(2 * ph) + 0.18f * sinf(3 * ph)) * 0.68f * env * (env > 0 ? 1 : 0);
                }
                s_pcm[k] = (int16_t)(v * gain * 20000);
            }
            audio_out_write(s_pcm, BLK);
        }
    }
}

static void task(void* arg)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        g_audio_hold = true;
        vTaskDelay(pdMS_TO_TICKS(60));  // let the song task notice and stop writing
        audio_out_start(RATE);
        audio_out_amp(true);
        const float vol = s_vol / 100.f;
        s_stop          = false;
        if (s_kind == BEEP_ALARM) {
            for (int rep = 0; !s_stop; rep++) {
                const float ramp = rep < 8 ? 0.3f + 0.7f * rep / 8 : 1.f;  // ~4 s per round: ~30 s to full volume
                play(ALARM, sizeof ALARM / sizeof ALARM[0], vol * ramp);
            }
        } else if (s_kind == BEEP_ATTENTION) {
            play(ATTN, 3, vol);
        } else {
            play(DONE_N, 3, vol);
        }
        memset(s_pcm, 0, sizeof s_pcm);
        for (int i = 0; i < 5; i++) {
            audio_out_write(s_pcm, BLK);  // flush the DMA buffers with silence
        }
        audio_out_amp(false);
        s_kind       = -1;
        g_audio_hold = false;  // the song (if any) sets its own rate and switches the amp on again
    }
}

void beeper_play(beep_t kind, int volume_pct)
{
    if (!s_task) {
        xTaskCreatePinnedToCore(task, "beeper", 3072, NULL, 7, &s_task, 0);
    }
    if (s_kind >= 0) {
        s_stop = true;  // finish the current one first
        for (int i = 0; i < 50 && s_kind >= 0; i++) {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
    }
    s_kind = kind;
    s_vol  = volume_pct;
    xTaskNotifyGive(s_task);
}

void beeper_stop(void) { s_stop = true; }
bool beeper_busy(void) { return s_kind >= 0; }
