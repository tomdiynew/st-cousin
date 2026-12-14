#pragma once
/* The settings panel of a mode: a long OK press in any mode opens it (rows of the mode's own settings, its light
 * and sound). OK (short) = next row, left/right = change, Back = save and close. One key: short = next row,
 * long = change, double click = close. A row without value() is an action ("Play again"): left/right/long runs
 * it and closes the panel. The rows of every mode are in mode_panels.c. */
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    const char* label;
    void (*value)(char* out, int n);  // NULL = action row
    void (*change)(int dir);          // value row: -1 / +1; action row: run
} prow_t;

typedef struct {
    int           n;
    const prow_t* rows;
} panel_def_t;

extern const panel_def_t g_panels[];  // by mode (n = 0: no panel, the long press is the mode's own)

void panel_open(int mode);
void panel_close(void);  // saves if something changed
bool panel_shown(void);
void panel_key(int ev);
void panel_render(uint16_t* strip, int y0, int y1);
