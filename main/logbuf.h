#pragma once
/* The log, kept in RTC memory that survives a software reset or crash: /api/log shows the last lines before the
 * previous restart and the reset reason, so a board without USB can still be debugged. */
void logbuf_init(void);   // first thing in app_main
void logbuf_register_http(void* server);
