#pragma once
/* The user manual (text in three languages + pictures) lives in the "roms" data partition as a small file pack
 * (tools/make_manual.py, uploaded with tools/push.sh manual), served at /m/<name>. Updating it needs no firmware. */
void manual_register_http(void* server);
