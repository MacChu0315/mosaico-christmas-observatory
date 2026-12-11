// SPDX-License-Identifier: Apache-2.0
#include "app_crank.h"

#include <inttypes.h>

#include "crank_encoder.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mosaico_module_drive_gen.h"

enum {
    POLL_MS = 10,
    REOPEN_DELAY_MS = 500,
    DISCOVERY_TIMEOUT_MS = 800,
    TASK_STACK_BYTES = 4096,
    TASK_PRIORITY = 4,
};

static const char *TAG = "app_crank";
static TaskHandle_t crank_task;
static portMUX_TYPE count_lock = portMUX_INITIALIZER_UNLOCKED;
static int64_t published_count;

static bool sample_encoder(void *ctx, int64_t *count, bool *allowed)
{
    (void)ctx;
    portENTER_CRITICAL(&count_lock);
    *count = published_count;
    portEXIT_CRITICAL(&count_lock);
    *allowed = false;
    return true;
}

static uint64_t clock_ms(void *ctx)
{
    (void)ctx;
    return (uint64_t)(esp_timer_get_time() / 1000);
}

const app_telescope_platform_t *app_crank_platform(void)
{
    static const app_telescope_platform_t platform = {
        .sample_encoder = sample_encoder,
        .clock_ms = clock_ms,
    };
    return &platform;
}

static void release_crank(mosaico_drive_gen_handle_t drive)
{
    esp_err_t last_error = ESP_OK;
    esp_err_t err;
    while ((err = mosaico_drive_gen_close(drive)) != ESP_OK) {
        if (err != last_error) {
            ESP_LOGW(TAG, "H2 crank release failed: %s", esp_err_to_name(err));
            last_error = err;
        }
        vTaskDelay(pdMS_TO_TICKS(REOPEN_DELAY_MS));
    }
}

/* This task owns the BSP handle and publishes only the cumulative UI count. */
static void poll_crank(void *arg)
{
    (void)arg;
    mosaico_drive_gen_config_t config = MOSAICO_DRIVE_GEN_DEFAULT_CONFIG();
    config.slot = MOSAICO_MODULE_MGR_SLOT_LEFT;
    config.allow_invalid_descriptor = true;  /* The confirmed H2 prototype has an invalid EEPROM descriptor. */
    config.discovery_timeout_ms = DISCOVERY_TIMEOUT_MS;
    config.adc_oversample = 2;
    const TickType_t poll_ticks = pdMS_TO_TICKS(POLL_MS) > 0 ? pdMS_TO_TICKS(POLL_MS) : 1;
    crank_encoder_t encoder = {0};
    esp_err_t last_open_error = ESP_OK;

    for (;;) {
        mosaico_drive_gen_handle_t drive = NULL;
        esp_err_t err = mosaico_drive_gen_open(&config, &drive);
        if (err != ESP_OK) {
            if (err != last_open_error) {
                ESP_LOGW(TAG, "H2 crank unavailable: %s", esp_err_to_name(err));
                last_open_error = err;
            }
            if (drive != NULL) {
                release_crank(drive);
            }
            vTaskDelay(pdMS_TO_TICKS(REOPEN_DELAY_MS));
            continue;
        }
        last_open_error = ESP_OK;

        bool attached = false;
        bool motion_reported = false;
        mosaico_drive_gen_telemetry_t sample;
        while ((err = mosaico_drive_gen_read(drive, &sample)) == ESP_OK) {
            if (!attached) {
                /* Every BSP handle starts a new raw count. Preserve the displayed position. */
                crank_encoder_attach(&encoder, sample.encoder_count);
                attached = true;
                ESP_LOGI(TAG, "H2 encoder ready in HARVEST mode");
            } else {
                const int64_t previous = encoder.count;
                const int64_t count = crank_encoder_update(&encoder, sample.encoder_count);
                if (count != previous) {
                    portENTER_CRITICAL(&count_lock);
                    published_count = count;
                    portEXIT_CRITICAL(&count_lock);
                    if (!motion_reported) {
                        ESP_LOGI(TAG, "H2 encoder moved: count=%" PRId64 ", forward polarity=%d",
                                 count, encoder.direction);
                        motion_reported = true;
                    }
                }
            }
            vTaskDelay(poll_ticks);
        }

        ESP_LOGW(TAG, "H2 encoder read failed: %s", esp_err_to_name(err));
        release_crank(drive);
        vTaskDelay(pdMS_TO_TICKS(REOPEN_DELAY_MS));
    }
}

esp_err_t app_crank_start(void)
{
    if (crank_task != NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xTaskCreate(poll_crank, "app_crank", TASK_STACK_BYTES, NULL, TASK_PRIORITY, &crank_task) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
