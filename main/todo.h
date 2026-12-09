#pragma once
#include <stdint.h>

/* To-do list: up to TODO_MAX items in NVS, edited on the web page (/api/todo). Shown as its own mode and as the
 * fourth calendar view; long press there = next page. */
#define TODO_MAX 20

void todo_init(void);
void todo_render(int64_t now_ms, uint16_t* strip, int y0, int y1, uint16_t accent);
void todo_next_page(void);
int  todo_open_count(void);
void todo_register_http(void* server);
void todo_step(int dir);  // left -1 / right +1 / back 0 = home
