#pragma once
#include <stdbool.h>

#include "esp_http_server.h"

/* Password for the web page (System tab). No password set = open, as before.
 * With one: every API needs the session cookie "stc" (given by POST /api/login, kept a year; changing or removing
 * the password signs every browser out), or the X-Token header (the secret admin token of a development build,
 * tools/push.sh), and while the setup hotspot runs everything is open (it needs a key held 8 s on the board,
 * so that is also the way back in after a forgotten password: System tab there, remove the password).
 * Open without login: the page itself, /api/info (tools/push.sh finds the board with it), /m/... (manual, Claude
 * hook installer) and the Claude hook's POST /api/claude status events. */
void auth_init(void);
bool auth_ok(httpd_req_t* req);           // may this request change / read settings?
bool auth_guard(httpd_req_t* req);        // auth_ok, else replies 401 {"login":true}; true = go on
void auth_register(httpd_handle_t srv, const httpd_uri_t* u, bool open);  // register, behind the guard unless open
void auth_register_http(httpd_handle_t srv);  // /api/login, /api/logout, /api/password
