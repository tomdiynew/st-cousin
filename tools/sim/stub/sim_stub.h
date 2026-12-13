/* Host stand-ins for the ESP-IDF / FreeRTOS APIs the firmware uses (tools/sim). Only what main.c and
 * modes.c need; behaviour lives in tools/sim/sim.c. */
#pragma once
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef int esp_err_t;
#define ESP_OK                        0
#define ESP_FAIL                      -1
#define ESP_ERR_NVS_NO_FREE_PAGES     0x110d
#define ESP_ERR_NVS_NEW_VERSION_FOUND 0x1110
#define ESP_ERROR_CHECK(x)            ((void)(x))

/* log */
#define ESP_LOGE(tag, fmt, ...) fprintf(stderr, "E %s: " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGW(tag, fmt, ...) fprintf(stderr, "W %s: " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGI(tag, fmt, ...) fprintf(stderr, "I %s: " fmt "\n", tag, ##__VA_ARGS__)
#define ESP_LOGD(tag, fmt, ...) ((void)0)

/* system */
int64_t  esp_timer_get_time(void);
uint32_t esp_get_free_heap_size(void);
void     esp_restart(void);
#define esp_reset_reason() 0
#define MALLOC_CAP_DMA      1
#define MALLOC_CAP_INTERNAL 2
#define heap_caps_malloc(n, caps) malloc(n)

/* timer */
typedef struct sim_timer* esp_timer_handle_t;
typedef struct {
    void (*callback)(void* arg);
    void*       arg;
    const char* name;
} esp_timer_create_args_t;
esp_err_t esp_timer_create(const esp_timer_create_args_t* a, esp_timer_handle_t* out);
esp_err_t esp_timer_start_periodic(esp_timer_handle_t t, uint64_t period_us);

/* FreeRTOS */
typedef int          BaseType_t;
typedef uint32_t     TickType_t;
typedef void*        TaskHandle_t;
typedef struct sim_sem* SemaphoreHandle_t;
#define pdFALSE           0
#define pdTRUE            1
#define pdPASS            1
#define portMAX_DELAY     0xffffffffu
#define pdMS_TO_TICKS(ms) ((TickType_t)(ms))  // CONFIG_FREERTOS_HZ=1000
void              vTaskDelay(TickType_t ticks);
void              vTaskDelete(TaskHandle_t t);
BaseType_t        xTaskCreatePinnedToCore(void (*fn)(void*), const char* name, uint32_t stack, void* arg, int prio,
                                          TaskHandle_t* out, int core);
SemaphoreHandle_t xSemaphoreCreateBinary(void);
BaseType_t        xSemaphoreTake(SemaphoreHandle_t s, TickType_t t);
BaseType_t        xSemaphoreGiveFromISR(SemaphoreHandle_t s, BaseType_t* woken);
BaseType_t        xSemaphoreGive(SemaphoreHandle_t s);

/* NVS: the mode comes from $SIM_MODE, saving it is recorded for the restart */
typedef uint32_t nvs_handle_t;
#define NVS_READONLY  0
#define NVS_READWRITE 1
esp_err_t nvs_flash_init(void);
esp_err_t nvs_flash_erase(void);
esp_err_t nvs_open(const char* ns, int mode, nvs_handle_t* h);
esp_err_t nvs_get_u8(nvs_handle_t h, const char* key, uint8_t* v);
esp_err_t nvs_set_u8(nvs_handle_t h, const char* key, uint8_t v);
static inline esp_err_t nvs_get_u32(nvs_handle_t h, const char* key, uint32_t* v) { (void)h; (void)key; (void)v; return -1; }
static inline esp_err_t nvs_set_u32(nvs_handle_t h, const char* key, uint32_t v) { (void)h; (void)key; (void)v; return ESP_OK; }
esp_err_t nvs_get_str(nvs_handle_t h, const char* key, char* v, size_t* n);
esp_err_t nvs_set_str(nvs_handle_t h, const char* key, const char* v);
esp_err_t nvs_get_blob(nvs_handle_t h, const char* key, void* v, size_t* n);
esp_err_t nvs_set_blob(nvs_handle_t h, const char* key, const void* v, size_t n);
esp_err_t nvs_get_i32(nvs_handle_t h, const char* key, int32_t* v);
esp_err_t nvs_set_i32(nvs_handle_t h, const char* key, int32_t v);
esp_err_t nvs_erase_key(nvs_handle_t h, const char* key);
esp_err_t nvs_commit(nvs_handle_t h);
void      nvs_close(nvs_handle_t h);

/* GPIO */
#define GPIO_NUM_0  0
#define GPIO_NUM_2  2
#define GPIO_NUM_13 13
#define GPIO_NUM_4  4
#define GPIO_NUM_5  5
#define GPIO_NUM_16 16
#define GPIO_NUM_17 17
#define GPIO_NUM_18 18
#define GPIO_NUM_21 21
#define GPIO_NUM_22 22
#define GPIO_NUM_23 23
#define GPIO_NUM_25 25
#define GPIO_NUM_26 26
#define GPIO_NUM_27 27
#define GPIO_NUM_32 32
#define GPIO_NUM_33 33
#define GPIO_NUM_34 34
#define GPIO_NUM_35 35
#define SPI3_HOST   2
#define GPIO_MODE_OUTPUT 2
#define gpio_reset_pin(p)          ((void)(p))
#define gpio_set_direction(p, m)   ((void)(p))
#define gpio_set_level(p, l)       ((void)(p))

/* LCD: every strip lands in the simulated screen */
typedef struct sim_panel*    esp_lcd_panel_handle_t;
typedef struct sim_panel_io* esp_lcd_panel_io_handle_t;
typedef struct {
    int dummy;
} esp_lcd_panel_io_event_data_t;
typedef bool (*esp_lcd_panel_io_color_trans_done_cb_t)(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t*,
                                                       void*);
typedef struct {
    esp_lcd_panel_io_color_trans_done_cb_t on_color_trans_done;
} esp_lcd_panel_io_callbacks_t;
esp_err_t esp_lcd_panel_io_register_event_callbacks(esp_lcd_panel_io_handle_t io, const esp_lcd_panel_io_callbacks_t* c,
                                                    void* ctx);
esp_err_t esp_lcd_panel_draw_bitmap(esp_lcd_panel_handle_t p, int x0, int y0, int x1, int y1, const void* data);
