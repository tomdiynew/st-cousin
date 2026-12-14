/* See settings.h */
#include "settings.h"

#include <string.h>

#include "board.h"
#include "nvs.h"

settings_t g_set = {
    .boot = SET_BOOT_MENU, .xmas_vol = 30, .xmas_loop = 1, .xmas_gap = 1,
    .city = "Lisbon", .lat = "38.7167", .lon = "-9.1333",
    .cal_unit = 0, .cal_24h = 1, .cal_week = 0, .cal_hol = 1 /* Italy */, .cal_rot = 0,
    .alarm_vol = 60, .claude_snd = 1, .claude_vol = 40, .trello_snd = 1, .trello_vol = 40, .tz_off = 0,
    .led_on = 1, .led_n = BOARD_LED_STRIP_N, .led_bri = 40, .led_ma = 5, .flip = 1, .led_spd = 5, .led_claude = 1, .led_clbri = 40, .eye_bri = 60, .eye_k = 1, .eye_rem = 1, .led_col = {0xFF1A0A, 0x10FF20, 0xFFA010},
};

static void get_str(nvs_handle_t h, const char* k, char* v, size_t n)
{
    size_t len = n;
    char   tmp[48];
    if (len <= sizeof tmp && nvs_get_str(h, k, tmp, &len) == ESP_OK) {
        memcpy(v, tmp, len);
        v[n - 1] = 0;
    }
}

static void get_u8(nvs_handle_t h, const char* k, uint8_t* v) { nvs_get_u8(h, k, v); }

void settings_load(void)
{
    nvs_handle_t h;
    if (nvs_open("buddy", NVS_READONLY, &h) != ESP_OK) {
        return;  // nothing saved yet: defaults
    }
    get_u8(h, "boot", &g_set.boot);
    get_u8(h, "keys", &g_set.keys);
    get_u8(h, "xvol", &g_set.xmas_vol);
    get_u8(h, "xloop", &g_set.xmas_loop);
    get_u8(h, "xgap", &g_set.xmas_gap);
    get_str(h, "city", g_set.city, sizeof g_set.city);
    get_str(h, "lat", g_set.lat, sizeof g_set.lat);
    get_str(h, "lon", g_set.lon, sizeof g_set.lon);
    get_u8(h, "cunit", &g_set.cal_unit);
    get_u8(h, "c24", &g_set.cal_24h);
    get_u8(h, "cweek", &g_set.cal_week);
    get_u8(h, "chol", &g_set.cal_hol);
    get_u8(h, "crot", &g_set.cal_rot);
    get_u8(h, "avol", &g_set.alarm_vol);
    get_u8(h, "csnd", &g_set.claude_snd);
    get_u8(h, "cvol", &g_set.claude_vol);
    get_u8(h, "tsnd", &g_set.trello_snd);
    get_u8(h, "tvol", &g_set.trello_vol);
    get_u8(h, "lon", &g_set.led_on);
    get_u8(h, "ln", &g_set.led_n);
    get_u8(h, "lbri", &g_set.led_bri);
    get_u8(h, "lma", &g_set.led_ma);
    get_u8(h, "flip", &g_set.flip);
    get_u8(h, "lfx", &g_set.led_fx);
    get_u8(h, "lwhen", &g_set.led_when);
    get_u8(h, "lspd", &g_set.led_spd);
    get_u8(h, "lcl", &g_set.led_claude);
    get_u8(h, "lclb", &g_set.led_clbri);
    get_u8(h, "ebri", &g_set.eye_bri);
    get_u8(h, "ek", &g_set.eye_k);
    get_u8(h, "erem", &g_set.eye_rem);
    for (int i = 0; i < 3; i++) {
        const char k[] = {'l', 'c', (char)('1' + i), 0};
        nvs_get_u32(h, k, &g_set.led_col[i]);
    }
    nvs_get_i32(h, "tzoff", &g_set.tz_off);
    nvs_close(h);
}

esp_err_t settings_save(void)
{
    nvs_handle_t h;
    esp_err_t    err = nvs_open("buddy", NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return err;
    }
    nvs_set_u8(h, "boot", g_set.boot);
    nvs_set_u8(h, "keys", g_set.keys);
    nvs_set_u8(h, "xvol", g_set.xmas_vol);
    nvs_set_u8(h, "xloop", g_set.xmas_loop);
    nvs_set_u8(h, "xgap", g_set.xmas_gap);
    nvs_set_str(h, "city", g_set.city);
    nvs_set_str(h, "lat", g_set.lat);
    nvs_set_str(h, "lon", g_set.lon);
    nvs_set_u8(h, "cunit", g_set.cal_unit);
    nvs_set_u8(h, "c24", g_set.cal_24h);
    nvs_set_u8(h, "cweek", g_set.cal_week);
    nvs_set_u8(h, "chol", g_set.cal_hol);
    nvs_set_u8(h, "crot", g_set.cal_rot);
    nvs_set_u8(h, "avol", g_set.alarm_vol);
    nvs_set_u8(h, "csnd", g_set.claude_snd);
    nvs_set_u8(h, "cvol", g_set.claude_vol);
    nvs_set_u8(h, "tsnd", g_set.trello_snd);
    nvs_set_u8(h, "tvol", g_set.trello_vol);
    nvs_set_u8(h, "lon", g_set.led_on);
    nvs_set_u8(h, "ln", g_set.led_n);
    nvs_set_u8(h, "lbri", g_set.led_bri);
    nvs_set_u8(h, "lma", g_set.led_ma);
    nvs_set_u8(h, "flip", g_set.flip);
    nvs_set_u8(h, "lfx", g_set.led_fx);
    nvs_set_u8(h, "lwhen", g_set.led_when);
    nvs_set_u8(h, "lspd", g_set.led_spd);
    nvs_set_u8(h, "lcl", g_set.led_claude);
    nvs_set_u8(h, "lclb", g_set.led_clbri);
    nvs_set_u8(h, "ebri", g_set.eye_bri);
    nvs_set_u8(h, "ek", g_set.eye_k);
    nvs_set_u8(h, "erem", g_set.eye_rem);
    for (int i = 0; i < 3; i++) {
        const char k[] = {'l', 'c', (char)('1' + i), 0};
        nvs_set_u32(h, k, g_set.led_col[i]);
    }
    nvs_set_i32(h, "tzoff", g_set.tz_off);
    err = nvs_commit(h);
    nvs_close(h);
    return err;
}
