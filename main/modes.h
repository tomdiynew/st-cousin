#pragma once
#include <stdint.h>

/* One mode runs per boot (no PSRAM: Classic BT, BLE and Wi-Fi never run together). Switching = NVS + restart. */
typedef enum { MODE_XMAS, MODE_SPEAKER, MODE_CLAUDE, MODE_CAL, MODE_COUNT } buddy_mode_t;

typedef struct {
    const char* name;                                       // ASCII, for the log
    const char* title;                                      // shown on screen (English)
    uint16_t    accent;                                     // panel-order RGB565
    void (*start)(void);                                    // once after boot (may be NULL)
    void (*render)(int64_t now_ms, uint16_t* strip, int y0, int y1);
    void (*on_long)(void);                                  // long press inside the mode (may be NULL)
} mode_def_t;

extern const mode_def_t g_modes[MODE_COUNT];

/* Restart into mode m (main.c): written to NVS key "once", used by the next boot only */
void buddy_restart_into(int m);
