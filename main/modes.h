#pragma once
#include <stdbool.h>
#include <stdint.h>

/* One mode runs per boot (no PSRAM: BLE and Wi-Fi are not kept together). Switching = NVS + restart. */
typedef enum { MODE_XMAS, MODE_CLAUDE, MODE_CAL, MODE_TODO, MODE_GAMES, MODE_EYE, MODE_TRELLO, MODE_SITES, MODE_COUNT } buddy_mode_t;

typedef struct {
    const char* name;                                       // ASCII, for the log
    const char* title;                                      // shown on screen (English)
    uint16_t    accent;                                     // panel-order RGB565
    void (*start)(void);                                    // once after boot (may be NULL)
    void (*render)(int64_t now_ms, uint16_t* strip, int y0, int y1);
    void (*on_long)(void);                                  // long press inside the mode (may be NULL)
    void (*on_step)(int dir);                               // left -1 / right +1 / back 0 = home (may be NULL)
    bool (*on_key)(int ev);                                 // every key first (incl. DOWN/UP); true = used (may be NULL)
    void (*frame)(int64_t now);  // once per frame before the strips; non-NULL also means render() is safe to call
                                 // from two cores at once on different rows (CPU0 then draws half of each strip)
} mode_def_t;

extern const mode_def_t g_modes[MODE_COUNT];

/* Restart into mode m (main.c): written to NVS key "once", used by the next boot only */
void buddy_restart_into(int m);

/* A short message at the bottom of the screen for 1.5 s (main.c) */
void buddy_toast(const char* text);
