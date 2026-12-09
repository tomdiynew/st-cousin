/* See speaker.h. Layout of the work:
 *  - Bluedroid callbacks (BT task) only copy state; the decoded PCM goes into a ring buffer,
 *  - spk_out task (core 0) mixes it to mono, applies the volume and writes it to I2S,
 *  - speaker_render (main loop) draws the page from the copied state. */
#include "speaker.h"

#include <stdio.h>
#include <string.h>

#include "audio_out.h"
#include "esp_a2dp_api.h"
#include "esp_avrc_api.h"
#include "esp_bt.h"
#include "esp_bt_device.h"
#include "esp_bt_main.h"
#include "esp_gap_bt_api.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/ringbuf.h"
#include "freertos/task.h"
#include "gfx.h"
#include "nvs.h"
#include "screen.h"
#include "ui.h"

static const char* TAG = "speaker";

#define DEV_NAME   "st-cousin"
#define RB_BYTES   (16 * 1024)  // ~90 ms of 44.1 kHz stereo
#define PREFILL    (8 * 1024)   // wait for this much after a start, so the first packets do not underrun
#define VOL_DEF    80           // AVRCP 0..127 before the phone says otherwise

typedef enum { ST_OFF, ST_WAIT, ST_CONNECTING, ST_CONNECTED, ST_PLAYING } spk_state_t;

static volatile spk_state_t s_state = ST_OFF;
static volatile int         s_vol   = VOL_DEF;  // 0..127
static volatile int         s_rate  = 44100;
static volatile int         s_level;            // peak of the last block, 0..32767 (meter)
static volatile bool        s_rate_changed;
static char                 s_peer[32];         // phone name (from the bond list / remote name)
static char                 s_title[64], s_artist[64];
static uint8_t              s_peer_bda[6];
static RingbufHandle_t      s_rb;
static uint8_t              s_tl;               // AVRCP transaction label
static int64_t              s_now, s_vol_shown_at = -100000;

static uint8_t tl(void) { return s_tl = (s_tl + 1) & 0x0F; }

static void copy_text(char* dst, size_t n, const uint8_t* src, int len)
{
    if (len < 0) {
        len = 0;
    }
    if ((size_t)len >= n) {
        len = (int)n - 1;
    }
    memcpy(dst, src, len);
    dst[len] = 0;
}

static void save_vol(int v)
{
    nvs_handle_t h;
    if (nvs_open("buddy", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, "btvol", (uint8_t)v);
        nvs_commit(h);
        nvs_close(h);
    }
}

/* ---- audio path ---- */

static void a2d_data_cb(const uint8_t* data, uint32_t len)
{
    if (s_rb && xRingbufferSend(s_rb, data, len, 0) != pdTRUE) {
        // full: the output task is behind, drop this packet (a short glitch instead of stalling the BT stack)
    }
}

static void out_task(void* arg)
{
    static int16_t mono[512];
    bool           primed = false;
    while (1) {
        if (s_rate_changed) {
            s_rate_changed = false;
            audio_out_set_rate(s_rate);
        }
        if (!primed) {
            UBaseType_t waiting;
            vRingbufferGetInfo(s_rb, NULL, NULL, NULL, NULL, &waiting);
            if (waiting < PREFILL) {
                vTaskDelay(pdMS_TO_TICKS(10));
                if (s_state != ST_PLAYING) {  // keep the amplifier fed with silence: no clicks
                    memset(mono, 0, sizeof mono);
                    audio_out_write(mono, 128);
                    s_level = 0;
                }
                continue;
            }
            primed = true;
        }
        size_t   got;
        int16_t* st = xRingbufferReceiveUpTo(s_rb, &got, pdMS_TO_TICKS(50), sizeof mono * 2);
        if (!st) {
            primed = false;  // underrun or stream stopped: prefill again
            continue;
        }
        const int n    = (int)(got / 4);  // stereo frames
        const int vol  = s_vol;
        int       peak = 0;
        // AVRCP volume is linear 0..127; a squared curve sounds closer to an even loudness step
        const int gain = vol * vol;       // 0..16129
        for (int i = 0; i < n; i++) {
            const int32_t v = ((int32_t)st[2 * i] + st[2 * i + 1]) / 2;
            const int32_t o = v * gain / 16129;
            mono[i]         = (int16_t)o;
            const int a     = o < 0 ? -o : o;
            if (a > peak) {
                peak = a;
            }
        }
        vRingbufferReturnItem(s_rb, st);
        s_level = peak;
        audio_out_write(mono, n);
    }
}

/* ---- Bluetooth callbacks ---- */

static void gap_cb(esp_bt_gap_cb_event_t ev, esp_bt_gap_cb_param_t* p)
{
    switch (ev) {
    case ESP_BT_GAP_AUTH_CMPL_EVT:
        if (p->auth_cmpl.stat == ESP_BT_STATUS_SUCCESS) {
            ESP_LOGI(TAG, "paired with %s", p->auth_cmpl.device_name);
            copy_text(s_peer, sizeof s_peer, p->auth_cmpl.device_name, strlen((char*)p->auth_cmpl.device_name));
        } else {
            ESP_LOGW(TAG, "pairing failed: %d", p->auth_cmpl.stat);
        }
        break;
    case ESP_BT_GAP_CFM_REQ_EVT:  // "just works": no display/keyboard, accept
        esp_bt_gap_ssp_confirm_reply(p->cfm_req.bda, true);
        break;
    case ESP_BT_GAP_READ_REMOTE_NAME_EVT:
        if (p->read_rmt_name.stat == ESP_BT_STATUS_SUCCESS) {
            copy_text(s_peer, sizeof s_peer, p->read_rmt_name.rmt_name, strlen((char*)p->read_rmt_name.rmt_name));
        }
        break;
    default:
        break;
    }
}

static void a2d_cb(esp_a2d_cb_event_t ev, esp_a2d_cb_param_t* p)
{
    switch (ev) {
    case ESP_A2D_CONNECTION_STATE_EVT:
        switch (p->conn_stat.state) {
        case ESP_A2D_CONNECTION_STATE_CONNECTED:
            memcpy(s_peer_bda, p->conn_stat.remote_bda, 6);
            s_state = ST_CONNECTED;
            esp_bt_gap_set_scan_mode(ESP_BT_NON_CONNECTABLE, ESP_BT_NON_DISCOVERABLE);
            esp_bt_gap_read_remote_name(s_peer_bda);
            ESP_LOGI(TAG, "connected");
            break;
        case ESP_A2D_CONNECTION_STATE_CONNECTING:
            s_state = ST_CONNECTING;
            break;
        case ESP_A2D_CONNECTION_STATE_DISCONNECTED:
            s_state = ST_WAIT;
            s_title[0] = s_artist[0] = 0;
            esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_GENERAL_DISCOVERABLE);
            ESP_LOGI(TAG, "disconnected, discoverable again");
            break;
        default:
            break;
        }
        break;
    case ESP_A2D_AUDIO_STATE_EVT:
        if (p->audio_stat.state == ESP_A2D_AUDIO_STATE_STARTED) {
            s_state = ST_PLAYING;
        } else if (s_state == ST_PLAYING) {
            s_state = ST_CONNECTED;
        }
        break;
    case ESP_A2D_AUDIO_CFG_EVT:
        if (p->audio_cfg.mcc.type == ESP_A2D_MCT_SBC) {
            const uint8_t sf = p->audio_cfg.mcc.cie.sbc_info.samp_freq;
            const int     r  = (sf & ESP_A2D_SBC_CIE_SF_32K)   ? 32000
                               : (sf & ESP_A2D_SBC_CIE_SF_44K) ? 44100
                               : (sf & ESP_A2D_SBC_CIE_SF_48K) ? 48000
                                                               : 16000;
            if (r != s_rate) {
                s_rate         = r;
                s_rate_changed = true;
            }
            ESP_LOGI(TAG, "SBC %d Hz", r);
        }
        break;
    default:
        break;
    }
}

static void ask_metadata(void)
{
    esp_avrc_ct_send_metadata_cmd(tl(), ESP_AVRC_MD_ATTR_TITLE | ESP_AVRC_MD_ATTR_ARTIST);
}

static void rc_ct_cb(esp_avrc_ct_cb_event_t ev, esp_avrc_ct_cb_param_t* p)
{
    switch (ev) {
    case ESP_AVRC_CT_CONNECTION_STATE_EVT:
        if (p->conn_stat.connected) {
            esp_avrc_ct_send_get_rn_capabilities_cmd(tl());
        }
        break;
    case ESP_AVRC_CT_GET_RN_CAPABILITIES_RSP_EVT: {
        esp_avrc_rn_evt_cap_mask_t caps = {.bits = p->get_rn_caps_rsp.evt_set.bits};
        ask_metadata();
        if (esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_TEST, &caps, ESP_AVRC_RN_TRACK_CHANGE)) {
            esp_avrc_ct_send_register_notification_cmd(tl(), ESP_AVRC_RN_TRACK_CHANGE, 0);
        }
        break;
    }
    case ESP_AVRC_CT_CHANGE_NOTIFY_EVT:
        if (p->change_ntf.event_id == ESP_AVRC_RN_TRACK_CHANGE) {
            ask_metadata();
            esp_avrc_ct_send_register_notification_cmd(tl(), ESP_AVRC_RN_TRACK_CHANGE, 0);  // notifications are one-shot
        }
        break;
    case ESP_AVRC_CT_METADATA_RSP_EVT:
        if (p->meta_rsp.attr_id == ESP_AVRC_MD_ATTR_TITLE) {
            copy_text(s_title, sizeof s_title, p->meta_rsp.attr_text, p->meta_rsp.attr_length);
        } else if (p->meta_rsp.attr_id == ESP_AVRC_MD_ATTR_ARTIST) {
            copy_text(s_artist, sizeof s_artist, p->meta_rsp.attr_text, p->meta_rsp.attr_length);
        }
        break;
    default:
        break;
    }
}

static void rc_tg_cb(esp_avrc_tg_cb_event_t ev, esp_avrc_tg_cb_param_t* p)
{
    switch (ev) {
    case ESP_AVRC_TG_SET_ABSOLUTE_VOLUME_CMD_EVT:
        s_vol          = p->set_abs_vol.volume & 0x7F;
        s_vol_shown_at = s_now;
        save_vol(s_vol);
        ESP_LOGI(TAG, "volume %d%%", s_vol * 100 / 127);
        break;
    case ESP_AVRC_TG_REGISTER_NOTIFICATION_EVT:
        if (p->reg_ntf.event_id == ESP_AVRC_RN_VOLUME_CHANGE) {
            esp_avrc_rn_param_t rn  = {.volume = (uint8_t)s_vol};
            esp_avrc_tg_send_rn_rsp(ESP_AVRC_RN_VOLUME_CHANGE, ESP_AVRC_RN_RSP_INTERIM, &rn);
        }
        break;
    default:
        break;
    }
}

/* Reconnect to the phone we were paired with last (most phones also do this by themselves) */
static void reconnect_last(void)
{
    int n = esp_bt_gap_get_bond_device_num();
    if (n <= 0) {
        return;
    }
    esp_bd_addr_t list[4];
    if (n > 4) {
        n = 4;
    }
    if (esp_bt_gap_get_bond_device_list(&n, list) == ESP_OK && n > 0) {
        ESP_LOGI(TAG, "reconnecting to the last paired device");
        esp_a2d_sink_connect(list[0]);
    }
}

void speaker_start(void)
{
    nvs_handle_t h;
    uint8_t      v;
    if (nvs_open("buddy", NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_u8(h, "btvol", &v) == ESP_OK) {
            s_vol = v & 0x7F;
        }
        nvs_close(h);
    }

    s_rb = xRingbufferCreate(RB_BYTES, RINGBUF_TYPE_BYTEBUF);
    if (!s_rb || audio_out_start(s_rate) != ESP_OK) {
        ESP_LOGE(TAG, "audio output init failed");
        return;
    }
    xTaskCreatePinnedToCore(out_task, "spk_out", 3072, NULL, 6, NULL, 0);

    ESP_ERROR_CHECK(esp_bt_controller_mem_release(ESP_BT_MODE_BLE));
    esp_bt_controller_config_t bc = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    esp_err_t                  err = esp_bt_controller_init(&bc);
    if (err == ESP_OK) {
        err = esp_bt_controller_enable(ESP_BT_MODE_CLASSIC_BT);
    }
    if (err == ESP_OK) {
        err = esp_bluedroid_init();
    }
    if (err == ESP_OK) {
        err = esp_bluedroid_enable();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "bluetooth init failed: %s", esp_err_to_name(err));
        return;
    }

    esp_bt_gap_set_device_name(DEV_NAME);
    esp_bt_gap_register_callback(gap_cb);
    esp_bt_io_cap_t iocap = ESP_BT_IO_CAP_NONE;  // Secure Simple Pairing, "just works": no PIN
    esp_bt_gap_set_security_param(ESP_BT_SP_IOCAP_MODE, &iocap, sizeof iocap);
    esp_bt_pin_code_t pin = {'0', '0', '0', '0'};  // only for very old legacy-pairing hosts
    esp_bt_gap_set_pin(ESP_BT_PIN_TYPE_FIXED, 4, pin);

    esp_avrc_ct_init();
    esp_avrc_ct_register_callback(rc_ct_cb);
    esp_avrc_tg_init();
    esp_avrc_tg_register_callback(rc_tg_cb);
    esp_avrc_rn_evt_cap_mask_t evs = {0};
    esp_avrc_rn_evt_bit_mask_operation(ESP_AVRC_BIT_MASK_OP_SET, &evs, ESP_AVRC_RN_VOLUME_CHANGE);
    esp_avrc_tg_set_rn_evt_cap(&evs);

    esp_a2d_register_callback(a2d_cb);
    esp_a2d_sink_register_data_callback(a2d_data_cb);
    esp_a2d_sink_init();

    esp_bt_gap_set_scan_mode(ESP_BT_CONNECTABLE, ESP_BT_GENERAL_DISCOVERABLE);
    s_state = ST_WAIT;
    const uint8_t* a = esp_bt_dev_get_address();
    ESP_LOGI(TAG, "\"%s\" %02x:%02x:%02x:%02x:%02x:%02x discoverable, volume %d%%", DEV_NAME, a[0], a[1], a[2], a[3],
             a[4], a[5], s_vol * 100 / 127);
    reconnect_last();
}

void speaker_long(void)
{
    if (s_state < ST_CONNECTED) {
        return;
    }
    const uint8_t key = s_state == ST_PLAYING ? ESP_AVRC_PT_CMD_PAUSE : ESP_AVRC_PT_CMD_PLAY;
    esp_avrc_ct_send_passthrough_cmd(tl(), key, ESP_AVRC_PT_CMD_STATE_PRESSED);
    esp_avrc_ct_send_passthrough_cmd(tl(), key, ESP_AVRC_PT_CMD_STATE_RELEASED);
    ESP_LOGI(TAG, "%s", key == ESP_AVRC_PT_CMD_PLAY ? "play" : "pause");
}

/* ---- screen ---- */

/* Text that fits `w` pixels: cut and end with "..." */
static void fit(const ui_font_t* f, const char* src, char* dst, size_t n, int w)
{
    snprintf(dst, n, "%s", src);
    if (ui_text_width(f, dst) <= w) {
        return;
    }
    for (size_t len = strlen(dst); len > 0; len--) {
        dst[len] = 0;
        if (len >= 3) {
            memcpy(dst + len - 3, "...", 4);
        }
        if (ui_text_width(f, dst) <= w) {
            return;
        }
    }
}

void speaker_render(int64_t now, uint16_t* strip, int y0, int y1)
{
    s_now                 = now;
    const uint16_t bg     = UI_RGB(14, 16, 22);
    const uint16_t accent = UI_RGB(40, 110, 230);
    const uint16_t txt = UI_RGB(235, 235, 235), dim = UI_RGB(140, 144, 152), off = UI_RGB(40, 44, 54);
    for (int i = 0; i < SCR_W * (y1 - y0); i++) {
        strip[i] = bg;
    }
    gfx_rect(0, 0, SCR_W, 6, accent, strip, y0, y1);
    ui_text_center(&ui_font_l, "BT Speaker", SCR_W / 2, 34, txt, strip, y0, y1);

    const spk_state_t st = s_state;
    const char*       line;
    char              buf[72];
    switch (st) {
    case ST_OFF: line = "Bluetooth failed"; break;
    case ST_WAIT: line = "Pair with \"" DEV_NAME "\""; break;
    case ST_CONNECTING: line = "Connecting..."; break;
    case ST_CONNECTED: line = s_peer[0] ? s_peer : "Connected"; break;
    default: snprintf(buf, sizeof buf, "%s", s_peer[0] ? s_peer : "Playing"); line = buf; break;
    }
    char fitbuf[72];
    fit(&ui_font_m, line, fitbuf, sizeof fitbuf, SCR_W - 24);
    ui_text_center(&ui_font_m, fitbuf, SCR_W / 2, 70, st >= ST_CONNECTED ? accent : dim, strip, y0, y1);

    /* level meter: 21 bars, mirrored from the middle; a slow "breathing" dot row while waiting */
    const int bars = 21, bw = 8, gap = 3, x0 = (SCR_W - (bars * bw + (bars - 1) * gap)) / 2, cy = 116, hmax = 64;
    const int lvl = st == ST_PLAYING ? s_level : 0;
    for (int b = 0; b < bars; b++) {
        const int d   = b < bars / 2 ? bars / 2 - b : b - bars / 2;  // distance from the middle
        int       h   = 4;
        uint16_t  col = off;
        if (st == ST_PLAYING) {
            // louder → taller; a little wobble from the time so it moves even on steady tones
            const int wob = (int)((now / 60 + b * 7) % 9);
            h             = 4 + (lvl * (hmax - 4) / 32767) * (bars / 2 + 1 - d) / (bars / 2 + 1) + wob;
            col           = accent;
        } else if (st == ST_WAIT && (now / 120) % bars == b) {
            col = dim;
        }
        if (h > hmax) {
            h = hmax;
        }
        ui_rrect(x0 + b * (bw + gap), cy - h / 2, bw, h, 3, col, strip, y0, y1);
    }

    if (s_title[0]) {
        fit(&ui_font_m, s_title, fitbuf, sizeof fitbuf, SCR_W - 24);
        ui_text_center(&ui_font_m, fitbuf, SCR_W / 2, 166, txt, strip, y0, y1);
        if (s_artist[0]) {
            fit(&ui_font_s, s_artist, fitbuf, sizeof fitbuf, SCR_W - 24);
            ui_text_center(&ui_font_s, fitbuf, SCR_W / 2, 188, dim, strip, y0, y1);
        }
    } else if (st == ST_CONNECTED) {
        ui_text_center(&ui_font_s, "Paused - long press: play", SCR_W / 2, 176, dim, strip, y0, y1);
    }

    /* volume bar at the bottom; bright for 2 s after the phone changed it */
    const int vw = SCR_W - 60, vx = 30, vy = SCR_H - 22;
    ui_rrect(vx, vy, vw, 8, 4, off, strip, y0, y1);
    ui_rrect(vx, vy, 8 + (vw - 8) * s_vol / 127, 8, 4, now - s_vol_shown_at < 2000 ? txt : dim, strip, y0, y1);
    snprintf(buf, sizeof buf, "%d%%", s_vol * 100 / 127);
    ui_text_center(&ui_font_s, buf, SCR_W / 2, vy - 14, dim, strip, y0, y1);
}
