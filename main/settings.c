/* See settings.h */
#include "settings.h"

#include "nvs.h"

settings_t g_set = {
    .boot = SET_BOOT_MENU, .xmas_vol = 30, .xmas_loop = 1, .xmas_gap = 1,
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
    err = nvs_commit(h);
    nvs_close(h);
    return err;
}
