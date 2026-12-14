/* The rows of every mode's settings panel (panel.h): the mode's own settings, then its light and its sound. */
#include <stdio.h>

#include "beeper.h"
#include "calendar.h"
#include "claude.h"
#include "eyecare.h"
#include "lights.h"
#include "modes.h"
#include "panel.h"
#include "settings.h"
#include "sites.h"
#include "song.h"
#include "todo.h"
#include "trello.h"

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int step10(int v, int dir, int lo, int hi) { return clampi((v + 5) / 10 * 10 + dir * 10, lo, hi); }
static void pct(char* o, int n, int v) { snprintf(o, n, "%d %%", v); }
static void onoff(char* o, int n, int v) { snprintf(o, n, "%s", v ? "On" : "Off"); }
static void show_strip(void)
{
    if (g_set.led_on) {
        lights_preview(3000);  // the change on the strip at once
    }
}

/* ---- shared: the LED strip and the alarm volume ---- */
static void v_led(char* o, int n) { onoff(o, n, g_set.led_on); }
static void c_led(int d) { g_set.led_on = !g_set.led_on, show_strip(); }
static void v_bri(char* o, int n) { pct(o, n, g_set.led_bri); }
static void c_bri(int d) { g_set.led_bri = (uint8_t)step10(g_set.led_bri, d, 10, 100), show_strip(); }
static void v_when(char* o, int n) { snprintf(o, n, "%s", g_set.led_when ? "Always" : "With song"); }
static void c_when(int d) { g_set.led_when = !g_set.led_when; }
static const char* const FX[LED_FX_COUNT] = {"Music", "Solid", "Breathe", "Rainbow", "Comet", "Twinkle", "Wave", "Fire", "Chase"};
static void v_fx(char* o, int n) { snprintf(o, n, "%s", FX[g_set.led_fx < LED_FX_COUNT ? g_set.led_fx : 0]); }
static void c_fx(int d) { g_set.led_fx = (uint8_t)((g_set.led_fx + d + LED_FX_COUNT) % LED_FX_COUNT), show_strip(); }
static void v_avol(char* o, int n) { pct(o, n, g_set.alarm_vol); }
static void c_avol(int d) { g_set.alarm_vol = (uint8_t)step10(g_set.alarm_vol, d, 0, 100), beeper_play(BEEP_DONE, g_set.alarm_vol); }

#define ROW_LED   {"LED strip", v_led, c_led}
#define ROW_BRI   {"Brightness", v_bri, c_bri}
#define ROW_WHEN  {"Lights", v_when, c_when}
#define ROW_AVOL  {"Alarm volume", v_avol, c_avol}

/* ---- Christmas ---- */
static void v_xvol(char* o, int n) { pct(o, n, g_set.xmas_vol); }
static void c_xvol(int d) { g_set.xmas_vol = (uint8_t)step10(g_set.xmas_vol, d, 0, 100); }
static void v_loop(char* o, int n) { onoff(o, n, g_set.xmas_loop); }
static void c_loop(int d) { g_set.xmas_loop = !g_set.xmas_loop; }
static const prow_t P_XMAS[] = {
    {"Play again", NULL, (void (*)(int))song_replay}, {"Song volume", v_xvol, c_xvol}, {"Repeat", v_loop, c_loop},
    ROW_LED, {"Effect", v_fx, c_fx}, ROW_BRI, ROW_AVOL,
};

/* ---- Claude ---- */
static const char* const CSND[4] = {"Off", "Both", "Needs you", "Done"};
static void v_cled(char* o, int n) { onoff(o, n, g_set.led_claude); }
static void c_cled(int d) { g_set.led_claude = !g_set.led_claude; }
static void v_cbri(char* o, int n) { pct(o, n, g_set.led_clbri); }
static void c_cbri(int d) { g_set.led_clbri = (uint8_t)step10(g_set.led_clbri, d, 10, 100); }
static void v_csnd(char* o, int n) { snprintf(o, n, "%s", CSND[g_set.claude_snd & 3]); }
static void c_csnd(int d)
{
    g_set.claude_snd = (uint8_t)((g_set.claude_snd + d + 4) % 4);
    if (g_set.claude_snd) {
        beeper_play(g_set.claude_snd == 3 ? BEEP_DONE : BEEP_ATTENTION, g_set.claude_vol);
    }
}
static void v_cvol(char* o, int n) { pct(o, n, g_set.claude_vol); }
static void c_cvol(int d) { g_set.claude_vol = (uint8_t)step10(g_set.claude_vol, d, 0, 100), beeper_play(BEEP_DONE, g_set.claude_vol); }
static const prow_t P_CLAUDE[] = {
    {"Strip shows Claude", v_cled, c_cled}, {"Brightness", v_cbri, c_cbri}, {"Sound", v_csnd, c_csnd},
    {"Volume", v_cvol, c_cvol}, {"Next session", NULL, (void (*)(int))claude_long}, ROW_LED,
};

/* ---- Calendar ---- */
static void v_24(char* o, int n) { onoff(o, n, g_set.cal_24h); }
static void c_24(int d) { g_set.cal_24h = !g_set.cal_24h; }
static void v_unit(char* o, int n) { snprintf(o, n, "%s", g_set.cal_unit ? "F" : "C"); }
static void c_unit(int d) { g_set.cal_unit = !g_set.cal_unit; }
static const uint8_t ROT[] = {0, 10, 30, 60};
static void v_rot(char* o, int n)
{
    if (g_set.cal_rot) {
        snprintf(o, n, g_set.cal_rot >= 60 ? "%d min" : "%d s", g_set.cal_rot >= 60 ? g_set.cal_rot / 60 : g_set.cal_rot);
    } else {
        snprintf(o, n, "Off");
    }
}
static void c_rot(int d)
{
    int i = 0;
    while (i < 3 && ROT[i] < g_set.cal_rot) {
        i++;
    }
    g_set.cal_rot = ROT[(i + d + 4) % 4];
}
static const prow_t P_CAL[] = {
    {"Next view", NULL, (void (*)(int))calendar_long}, {"24-hour clock", v_24, c_24}, {"Degrees", v_unit, c_unit},
    {"Auto view", v_rot, c_rot}, ROW_LED, ROW_BRI, ROW_WHEN, ROW_AVOL,
};

/* ---- To-do ---- */
static const prow_t P_TODO[] = {
    {"Next page", NULL, (void (*)(int))todo_next_page}, ROW_LED, ROW_BRI, ROW_WHEN, ROW_AVOL,
};

/* ---- Eye Care: the lamp is the light ---- */
static const char* const REM[3] = {"Off", "Screen+chime", "Screen"};
static void v_ebri(char* o, int n) { pct(o, n, g_set.eye_bri); }
static void c_ebri(int d) { eye_step(d); }
static void v_ek(char* o, int n) { static const char* const K[] = {"2700 K", "3000 K", "3500 K", "4000 K", "5000 K"}; snprintf(o, n, "%s", K[g_set.eye_k % 5]); }
static void c_ek(int d) { g_set.eye_k = (uint8_t)((g_set.eye_k + d + 5) % 5), eye_step(0); }
static void v_rem(char* o, int n) { snprintf(o, n, "%s", REM[g_set.eye_rem % 3]); }
static void c_rem(int d) { g_set.eye_rem = (uint8_t)((g_set.eye_rem + d + 3) % 3); }
static const prow_t P_EYE[] = {
    {"Lamp", v_ebri, c_ebri}, {"Colour", v_ek, c_ek}, {"Eye breaks", v_rem, c_rem}, ROW_AVOL,
};

/* ---- Trello ---- */
static void v_tsnd(char* o, int n) { onoff(o, n, g_set.trello_snd); }
static void c_tsnd(int d) { g_set.trello_snd = !g_set.trello_snd; }
static void v_tvol(char* o, int n) { pct(o, n, g_set.trello_vol); }
static void c_tvol(int d) { g_set.trello_vol = (uint8_t)step10(g_set.trello_vol, d, 0, 100), beeper_play(BEEP_DONE, g_set.trello_vol); }
static void tr_refresh(int d) { trello_long(); }
static const prow_t P_TRELLO[] = {
    {"Refresh now", NULL, tr_refresh}, {"Chime on move", v_tsnd, c_tsnd}, {"Volume", v_tvol, c_tvol},
    ROW_LED, ROW_BRI, ROW_WHEN,
};

/* ---- Sites ---- */
static const uint8_t EVERY[] = {1, 5, 10, 15, 30, 60};
static void v_every(char* o, int n) { snprintf(o, n, g_sites_opt.every >= 60 ? "1 hour" : "%d min", g_sites_opt.every); }
static void c_every(int d)
{
    int i = 0;
    while (i < 5 && EVERY[i] < g_sites_opt.every) {
        i++;
    }
    g_sites_opt.every = EVERY[clampi(i + d, 0, 5)];
}
static void v_sled(char* o, int n) { onoff(o, n, g_sites_opt.led); }
static void c_sled(int d) { g_sites_opt.led = !g_sites_opt.led; }
static const char* const SSND[3] = {"Off", "When down", "Down + up"};
static void v_ssnd(char* o, int n) { snprintf(o, n, "%s", SSND[g_sites_opt.snd % 3]); }
static void c_ssnd(int d)
{
    g_sites_opt.snd = (uint8_t)((g_sites_opt.snd + d + 3) % 3);
    if (g_sites_opt.snd) {
        beeper_play(BEEP_ATTENTION, g_sites_opt.vol);
    }
}
static void v_svol(char* o, int n) { pct(o, n, g_sites_opt.vol); }
static void c_svol(int d) { g_sites_opt.vol = (uint8_t)step10(g_sites_opt.vol, d, 0, 100), beeper_play(BEEP_ATTENTION, g_sites_opt.vol); }
static void si_check(int d) { sites_long(); }
static const prow_t P_SITES[] = {
    {"Check now", NULL, si_check}, {"Check every", v_every, c_every}, {"Red when down", v_sled, c_sled},
    {"Sound", v_ssnd, c_ssnd}, {"Volume", v_svol, c_svol}, ROW_LED, ROW_BRI,
};

#define P(a) {sizeof a / sizeof a[0], a}
const panel_def_t g_panels[MODE_COUNT] = {
    [MODE_XMAS] = P(P_XMAS), [MODE_CLAUDE] = P(P_CLAUDE), [MODE_CAL] = P(P_CAL),       [MODE_TODO] = P(P_TODO),
    [MODE_EYE] = P(P_EYE),   [MODE_TRELLO] = P(P_TRELLO), [MODE_SITES] = P(P_SITES),  // games: their keys are the game
};
