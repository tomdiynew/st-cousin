/* See settings.h */
#include "settings.h"

#include <stdio.h>
#include <string.h>

#include "nvs.h"

settings_t g_set = {
    .boot = SET_BOOT_MENU, .xmas_vol = 60, .xmas_loop = 1, .xmas_gap = 1, .bt_name = "st-cousin", .bt_vol = 80,
};

static void get_u8(nvs_handle_t h, const char* k, uint8_t* v) { nvs_get_u8(h, k, v); }

void settings_load(void)
{
    nvs_handle_t h;
    if (nvs_open("buddy", NVS_READONLY, &h) != ESP_OK) {
        return;  // nothing saved yet: defaults
    }
    get_u8(h, "boot", &g_set.boot);
    get_u8(h, "xvol", &g_set.xmas_vol);
    get_u8(h, "xloop", &g_set.xmas_loop);
    get_u8(h, "xgap", &g_set.xmas_gap);
    get_u8(h, "btvol", &g_set.bt_vol);
    size_t n = sizeof g_set.bt_name;
    char   name[sizeof g_set.bt_name];
    if (nvs_get_str(h, "btname", name, &n) == ESP_OK && name[0]) {
        snprintf(g_set.bt_name, sizeof g_set.bt_name, "%s", name);
    }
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
    nvs_set_u8(h, "xvol", g_set.xmas_vol);
    nvs_set_u8(h, "xloop", g_set.xmas_loop);
    nvs_set_u8(h, "xgap", g_set.xmas_gap);
    nvs_set_u8(h, "btvol", g_set.bt_vol);
    nvs_set_str(h, "btname", g_set.bt_name);
    err = nvs_commit(h);
    nvs_close(h);
    return err;
}
