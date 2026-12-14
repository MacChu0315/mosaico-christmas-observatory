// SPDX-License-Identifier: Apache-2.0
#include "album_device.h"

#include <stdatomic.h>
#include "bsp/button.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"

static const char *TAG = "obs_album";
static const char *NAMESPACE = "observatory";
static const char *SEEN_KEY = "seen_v1";
static TaskHandle_t writer;
static button_handle_t buttons[BSP_BUTTON_NUM];
static atomic_uint presses;

static void ai_pressed(void *button, void *ctx)
{
    (void)button;
    (void)ctx;
    atomic_fetch_xor(&presses, 1U);
}

static bool take_press(void *ctx)
{
    (void)ctx;
    return atomic_exchange(&presses, 0) != 0;
}

static esp_err_t load_progress(uint16_t *seen)
{
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NAMESPACE, NVS_READONLY, &handle);
    if (err == ESP_OK) {
        err = nvs_get_u16(handle, SEEN_KEY, seen);
        nvs_close(handle);
    }
    return err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : err;
}

static void write_progress(void *ctx)
{
    (void)ctx;
    for (;;) {
        uint32_t mask;
        if (xTaskNotifyWait(0, UINT32_MAX, &mask, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        nvs_handle_t handle;
        esp_err_t err = nvs_open(NAMESPACE, NVS_READWRITE, &handle);
        if (err == ESP_OK) {
            err = nvs_set_u16(handle, SEEN_KEY, (uint16_t)mask);
            if (err == ESP_OK) {
                err = nvs_commit(handle);
            }
            nvs_close(handle);
        }
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Save failed: %s", esp_err_to_name(err));
        } else {
            ESP_LOGI(TAG, "Saved discoveries: 0x%03x", (unsigned)mask);
        }
    }
}

static void save_seen(void *ctx, uint16_t seen)
{
    (void)ctx;
    /* Every notification contains the entire collection, including earlier discoveries. */
    xTaskNotify(writer, seen, eSetValueWithOverwrite);
}

esp_err_t album_device_init(app_telescope_platform_t *platform)
{
    if (!platform || buttons[BSP_BUTTON_AI] || writer) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t err = load_progress(&platform->initial_seen);
    if (err == ESP_OK && xTaskCreate(write_progress, "obs_album", 4096, NULL, 2, &writer) == pdPASS) {
        platform->save_seen = save_seen;
    } else {
        ESP_LOGW(TAG, "Album progress is session-only: %s", esp_err_to_name(err == ESP_OK ? ESP_ERR_NO_MEM : err));
    }
    int count = 0;
    err = bsp_iot_button_create(buttons, &count, BSP_BUTTON_NUM);
    if (err != ESP_OK) {
        return err;
    }
    err = iot_button_register_cb(buttons[BSP_BUTTON_AI], BUTTON_PRESS_DOWN, NULL, ai_pressed, NULL);
    if (err != ESP_OK) {
        ESP_ERROR_CHECK_WITHOUT_ABORT(iot_button_delete(buttons[BSP_BUTTON_AI]));
        buttons[BSP_BUTTON_AI] = NULL;
        return err;
    }
    platform->take_album_press = take_press;
    ESP_LOGI(TAG, "AI button ready, discoveries: 0x%03x", platform->initial_seen);
    return ESP_OK;
}
