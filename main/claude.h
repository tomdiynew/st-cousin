#pragma once
#include <stdint.h>

/* Mode 2: Claude Code status. Hooks on the computer (tools/claude/) POST each event to /api/claude; the board
 * keeps up to CLAUDE_MAX sessions and shows the most urgent one as a face (robot eyes) + a line of text.
 * Events arrive in every mode; only this mode shows them (and chimes). */
#define CLAUDE_MAX 4

typedef enum { CS_READY, CS_DONE, CS_WORKING, CS_WAITING } claude_state_t;  // higher = more urgent

void claude_start(void);
void claude_render(int64_t now_ms, uint16_t* strip, int y0, int y1);
void claude_long(void);  // show the next session   // show the next session
void claude_register_http(void* server);
void claude_event(const char* sid, const char* event, const char* project, const char* tool, const char* kind);
void claude_step(int dir);  // left -1 / right +1 / back 0 = home

/* For the LED strip: -1 = Claude mode is not on screen; else CL_LIGHT_* of the most urgent session, since_ms = when
 * that state began (esp_timer ms) */
enum { CL_LIGHT_OFF, CL_LIGHT_DONE, CL_LIGHT_WORKING, CL_LIGHT_WAITING, CL_LIGHT_QUIET };
int claude_light(int64_t* since_ms);
