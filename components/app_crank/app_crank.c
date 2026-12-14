// SPDX-License-Identifier: Apache-2.0
#include "app_crank.h"

#include <inttypes.h>
#include <stdio.h>

#include "crank_encoder.h"
#include "crank_return.h"
#include "driver/gpio.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mosaico_module_drive_gen.h"

enum {
    POLL_MS = 10,
    SAMPLE_TIMEOUT_US = 80000,
    QUIET_BEFORE_RETURN_US = 200000,
    COMMAND_TIMEOUT_US = 160000,
    DRIVE_WATCHDOG_US = 60000,
    DRIVE_READBACK_AFTER_US = 100000,
    DRIVE_READBACK_SAMPLES = 64,
    CRANK_SERVICE_ID = 0x4f42,
    READ_STATUS_METHOD_ID = 1,
    REOPEN_DELAY_MS = 500,
    DISCOVERY_TIMEOUT_MS = 800,
    TASK_STACK_BYTES = 4096,
    TASK_PRIORITY = 4,
};

static const char *TAG = "app_crank";
/* DRIVE_CMD for the confirmed left H2 module. Pulling it low disables the H-bridge. */
static const gpio_num_t H2_DRIVE_CMD = GPIO_NUM_48;
static const gpio_num_t H2_PWM1 = GPIO_NUM_13;
static const gpio_num_t H2_PWM2 = GPIO_NUM_12;
static TaskHandle_t crank_task;
static esp_timer_handle_t drive_watchdog;
static portMUX_TYPE sample_lock = portMUX_INITIALIZER_UNLOCKED;
typedef struct {
    const char *fault;
    int64_t start_count;
    int64_t stop_count;
    int64_t readback_count;
    uint32_t attempts;
    unsigned probes;
    bool paused;
    bool manual_only;
    int duty;
    int peak_duty;
    int vbuf_mv;
    int command_level;
    int pwm1_high;
    int pwm2_high;
    bool readback_valid;
    bool returned;
} crank_diagnostics_t;

static struct {
    int64_t count;
    int64_t sampled_at_us;
    int64_t return_target;
    int64_t requested_at_us;
    int64_t drive_deadline_us;
    crank_diagnostics_t diagnostics;
    bool polling_started;
    bool input_enabled;
    int direction;
    bool quiet;
    bool faulted;
} published;

typedef struct {
    crank_return_t motion;
    int64_t suspended_us;
    int16_t applied_duty;
    bool driving;
    bool readback_available;
    bool readback_logged;
} return_drive_t;

static esp_err_t read_status_rpc(const esp_iris_rpc_request_t *request,
                                 uint8_t *response, size_t capacity, size_t *size, void *ctx)
{
    (void)ctx;
    if (request->payload_size != 0) {
        return ESP_ERR_INVALID_SIZE;
    }
    portENTER_CRITICAL(&sample_lock);
    const crank_diagnostics_t diag = published.diagnostics;
    const int64_t count = published.count;
    const int64_t sampled_at_us = published.sampled_at_us;
    const int64_t target = published.return_target;
    const bool quiet = published.quiet;
    const bool driving = published.drive_deadline_us > 0;
    const bool requested = published.requested_at_us > 0;
    const bool enabled = published.input_enabled;
    const int direction = published.direction;
    portEXIT_CRITICAL(&sample_lock);
    const int64_t sample_age_us = sampled_at_us > 0 ? esp_timer_get_time() - sampled_at_us : -1;
    const int written = snprintf((char *)response, capacity,
                                 "{\"enabled\":%s,\"direction\":%d,\"count\":%" PRId64 ",\"sample_age_us\":%" PRId64 ",\"quiet\":%s,"
                                 "\"requested\":%s,\"driving\":%s,\"target\":%" PRId64 ",\"attempts\":%" PRIu32 ","
                                 "\"start_count\":%" PRId64 ",\"stop_count\":%" PRId64 ",\"returned\":%s,\"fault\":\"%s\","
                                 "\"readback_valid\":%s,\"readback_count\":%" PRId64 ",\"duty_permille\":%d,"
                                 "\"peak_duty_permille\":%d,\"vbuf_mv\":%d,"
                                 "\"paused\":%s,\"probes\":%u,\"manual_only\":%s,"
                                 "\"drive_cmd\":%d,\"pwm1_high\":%d,\"pwm2_high\":%d,\"pwm_samples\":%d}",
                                 enabled ? "true" : "false", direction, count, sample_age_us, quiet ? "true" : "false",
                                 requested ? "true" : "false",
                                 driving ? "true" : "false", target, diag.attempts, diag.start_count, diag.stop_count,
                                 diag.returned ? "true" : "false", diag.fault ? diag.fault : "",
                                 diag.readback_valid ? "true" : "false", diag.readback_count, diag.duty,
                                 diag.peak_duty, diag.vbuf_mv,
                                 diag.paused ? "true" : "false", diag.probes, diag.manual_only ? "true" : "false",
                                 diag.command_level, diag.pwm1_high, diag.pwm2_high, DRIVE_READBACK_SAMPLES);
    if (written < 0 || (size_t)written >= capacity) {
        return ESP_ERR_INVALID_SIZE;
    }
    *size = (size_t)written;
    return ESP_OK;
}

static void set_input_enabled(void *ctx, bool enabled)
{
    (void)ctx;
    portENTER_CRITICAL(&sample_lock);
    published.input_enabled = enabled;
    if (!enabled) {
        published.requested_at_us = 0;
    }
    portEXIT_CRITICAL(&sample_lock);
}

static bool sample_encoder(void *ctx, int64_t *count, bool *allowed)
{
    (void)ctx;
    portENTER_CRITICAL(&sample_lock);
    *count = published.count;
    const int64_t sampled_at_us = published.sampled_at_us;
    const bool polling_started = published.polling_started;
    /* Keep the same request, deadline and probe budget through an unpowered
     * pause. The worker separately checks for a quiet shaft before restart. */
    const bool ready = published.input_enabled && (published.quiet || published.requested_at_us > 0);
    portEXIT_CRITICAL(&sample_lock);
    const bool fresh = sampled_at_us > 0 && esp_timer_get_time() - sampled_at_us < SAMPLE_TIMEOUT_US;
    *allowed = fresh && ready;
    /* Before startup the logical coordinate is zero. Afterwards require live H2 samples. */
    return !polling_started || fresh;
}

static void command_return(void *ctx, bool active, int64_t target)
{
    (void)ctx;
    const int64_t requested_at_us = active ? esp_timer_get_time() : 0;
    portENTER_CRITICAL(&sample_lock);
    if (active && published.input_enabled && !published.faulted) {
        published.return_target = target;
        published.requested_at_us = requested_at_us;
    } else {
        published.requested_at_us = 0;
    }
    portEXIT_CRITICAL(&sample_lock);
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
        .command_return = command_return,
        .clock_ms = clock_ms,
        .set_input_enabled = set_input_enabled,
    };
    return &platform;
}

static void latch_fault_locked(const char *reason)
{
    (void)gpio_set_level(H2_DRIVE_CMD, 0);
    published.drive_deadline_us = 0;
    published.diagnostics.paused = false;
    if (!published.faulted) {
        published.diagnostics.fault = reason;
        published.diagnostics.stop_count = published.count;
    }
    published.faulted = true;
}

/* Separate from both the GSP task and the task making potentially blocking BSP calls. */
static void check_drive_deadline(void *arg)
{
    (void)arg;
    const int64_t now_us = esp_timer_get_time();
    portENTER_CRITICAL(&sample_lock);
    const bool expired = published.drive_deadline_us > 0 && now_us >= published.drive_deadline_us;
    if (expired) {
        latch_fault_locked("output lease expired");
    }
    portEXIT_CRITICAL(&sample_lock);
    if (expired) {
        ESP_LOGE(TAG, "H2 return stopped: output lease expired");
    }
}

static void stop_with_fault(const char *reason)
{
    portENTER_CRITICAL(&sample_lock);
    latch_fault_locked(reason);
    portEXIT_CRITICAL(&sample_lock);
    ESP_LOGW(TAG, "H2 return stopped: %s", reason);
}

static bool enable_drive_readback(void)
{
    return gpio_input_enable(H2_DRIVE_CMD) == ESP_OK &&
           gpio_input_enable(H2_PWM1) == ESP_OK && gpio_input_enable(H2_PWM2) == ESP_OK;
}

static void log_drive_readback(bool available, int16_t duty, int64_t count, int vbuf_mv)
{
    int pwm1_high = -1;
    int pwm2_high = -1;
    int command = -1;
    if (available) {
        enum { SPACING_US = 7 };
        pwm1_high = 0;
        pwm2_high = 0;
        command = gpio_get_level(H2_DRIVE_CMD);
        for (unsigned i = 0; i < DRIVE_READBACK_SAMPLES; ++i) {
            pwm1_high += gpio_get_level(H2_PWM1) != 0;
            pwm2_high += gpio_get_level(H2_PWM2) != 0;
            esp_rom_delay_us(SPACING_US);
        }
    }
    portENTER_CRITICAL(&sample_lock);
    published.diagnostics.readback_valid = available;
    published.diagnostics.readback_count = count;
    published.diagnostics.duty = duty;
    published.diagnostics.vbuf_mv = vbuf_mv;
    published.diagnostics.command_level = command;
    published.diagnostics.pwm1_high = pwm1_high;
    published.diagnostics.pwm2_high = pwm2_high;
    portEXIT_CRITICAL(&sample_lock);
    ESP_LOGI(TAG, "H2 return output: duty=%d count=%" PRId64 " VBUF=%d mV CMD=%d PWM-high=%d/%d of %d",
             duty, count, vbuf_mv, command, pwm1_high, pwm2_high, DRIVE_READBACK_SAMPLES);
}

static esp_err_t stop_drive(mosaico_drive_gen_handle_t drive, return_drive_t *state)
{
    if (!state->driving) {
        return ESP_OK;
    }
    const esp_err_t err = mosaico_drive_gen_set_mode(drive, MOSAICO_DRIVE_GEN_MODE_HARVEST);
    if (err != ESP_OK) {
        stop_with_fault(esp_err_to_name(err));
        return err;
    }
    portENTER_CRITICAL(&sample_lock);
    published.drive_deadline_us = 0;
    portEXIT_CRITICAL(&sample_lock);
    state->driving = false;
    state->applied_duty = 0;
    return ESP_OK;
}

static esp_err_t update_return(mosaico_drive_gen_handle_t drive, return_drive_t *state,
                               const crank_encoder_t *encoder, int64_t now_us,
                               const mosaico_drive_gen_telemetry_t *sample, bool quiet)
{
    crank_return_t *motion = &state->motion;
    portENTER_CRITICAL(&sample_lock);
    const int64_t requested_at_us = published.requested_at_us;
    const int64_t target = published.return_target;
    const bool faulted = published.faulted;
    const bool enabled = published.input_enabled;
    portEXIT_CRITICAL(&sample_lock);

    if (!enabled) {
        if (motion->started && !state->suspended_us) {
            state->suspended_us = now_us;
        }
        return stop_drive(drive, state);
    }
    if (state->suspended_us) {
        /* Closing the album needs a new UI request and a quiet crank. Keep
         * the current round's drive budget and lockouts across the pause. */
        if (!faulted && encoder->count > target && (!requested_at_us || !quiet)) {
            return ESP_OK;
        }
        const int64_t paused_us = now_us - state->suspended_us;
        state->suspended_us = 0;
        motion->started_us += paused_us;
        motion->progress_us += paused_us;
        motion->stage_until_us += paused_us;
        motion->duty = 0;
    }
    if (faulted || requested_at_us == 0 || now_us - requested_at_us >= COMMAND_TIMEOUT_US) {
        if (!faulted && encoder->count > target && motion->started && motion->stop == CRANK_RETURN_OK) {
            stop_with_fault("return request lost");
        }
        if (motion->started) {
            portENTER_CRITICAL(&sample_lock);
            published.diagnostics.paused = false;
            published.diagnostics.manual_only = false;
            portEXIT_CRITICAL(&sample_lock);
        }
        *motion = (crank_return_t) {
            0
        };
        state->readback_logged = false;
        return stop_drive(drive, state);
    }
    if (!state->driving && !quiet) {
        return ESP_OK;
    }

    if (motion->stop == CRANK_RETURN_STALLED) {
        return ESP_OK;
    }
    const crank_return_stage_t previous_stage = motion->stage;
    const int16_t duty = crank_return_duty(motion, now_us, encoder->count, target, encoder->direction,
                                           sample->speed_cps);
    if (motion->stop != CRANK_RETURN_OK && motion->stop != CRANK_RETURN_STALLED) {
        static const char *const reasons[] = {
            [CRANK_RETURN_TIMEOUT] = "time limit reached",
            [CRANK_RETURN_WRONG_WAY] = "encoder moved against return",
            [CRANK_RETURN_OVERSPEED] = "speed limit exceeded",
        };
        stop_with_fault(reasons[motion->stop]);
    }
    if (duty == 0) {
        const bool at_target = state->driving && encoder->count <= target;
        const esp_err_t err = stop_drive(drive, state);
        if (err != ESP_OK) {
            return err;
        }
        if (!at_target && (previous_stage != motion->stage || motion->stop == CRANK_RETURN_STALLED)) {
            const bool exhausted = motion->stop == CRANK_RETURN_STALLED;
            portENTER_CRITICAL(&sample_lock);
            published.diagnostics.paused = !exhausted;
            published.diagnostics.manual_only = exhausted;
            published.diagnostics.stop_count = encoder->count;
            portEXIT_CRITICAL(&sample_lock);
            ESP_LOGI(TAG, "H2 return %s at count=%" PRId64, exhausted ? "needs manual return" : "paused", encoder->count);
        }
        if (at_target) {
            portENTER_CRITICAL(&sample_lock);
            published.diagnostics.returned = true;
            published.diagnostics.stop_count = encoder->count;
            portEXIT_CRITICAL(&sample_lock);
            ESP_LOGI(TAG, "H2 returned to target: count=%" PRId64, encoder->count);
        }
        return ESP_OK;
    }

    if (!state->driving) {
        /* Establish DRIVE with zero PWM before arming the independent cutoff. */
        const esp_err_t err = mosaico_drive_gen_set_mode(drive, MOSAICO_DRIVE_GEN_MODE_DRIVE);
        if (err != ESP_OK) {
            stop_with_fault(esp_err_to_name(err));
            return err;
        }
        state->driving = true;
        portENTER_CRITICAL(&sample_lock);
        if (motion->stage == CRANK_RETURN_PROBE) {
            published.diagnostics.paused = false;
            published.diagnostics.probes = motion->probes;
        } else {
            const uint32_t attempts = published.diagnostics.attempts + 1;
            published.diagnostics = (crank_diagnostics_t) {
                .attempts = attempts,
                .start_count = encoder->count,
            };
        }
        portEXIT_CRITICAL(&sample_lock);
        ESP_LOGI(TAG, "H2 return %s: count=%" PRId64 ", target=%" PRId64,
                 motion->stage == CRANK_RETURN_PROBE ? "probe" : "started", encoder->count, target);
    } else if (previous_stage == CRANK_RETURN_PROBE && motion->stage == CRANK_RETURN_RUN) {
        ESP_LOGI(TAG, "H2 return resumed: count=%" PRId64, encoder->count);
    }

    const int64_t arm_time_us = esp_timer_get_time();
    portENTER_CRITICAL(&sample_lock);
    const bool expired = published.drive_deadline_us > 0 && arm_time_us >= published.drive_deadline_us;
    if (expired) {
        latch_fault_locked("output lease expired");
    }
    const int64_t command_deadline_us = published.requested_at_us + COMMAND_TIMEOUT_US;
    const bool can_drive = !published.faulted && published.requested_at_us > 0 &&
                           arm_time_us < command_deadline_us;
    if (can_drive) {
        const int64_t worker_deadline_us = arm_time_us + DRIVE_WATCHDOG_US;
        published.drive_deadline_us = command_deadline_us < worker_deadline_us ? command_deadline_us : worker_deadline_us;
    }
    portEXIT_CRITICAL(&sample_lock);
    if (expired) {
        ESP_LOGE(TAG, "H2 return stopped: output lease expired");
    }
    if (!can_drive) {
        return stop_drive(drive, state);
    }

    /* The BSP is already in DRIVE, so this update only changes PWM. A watchdog
     * cutoff between arming and this call cannot be undone by this call. */
    if (state->applied_duty != duty) {
        const esp_err_t err = mosaico_drive_gen_set_drive_brake(drive, duty);
        if (err != ESP_OK) {
            stop_with_fault(esp_err_to_name(err));
            return err;
        }
        state->applied_duty = duty;
        const int magnitude = duty > 0 ? duty : -duty;
        portENTER_CRITICAL(&sample_lock);
        if (magnitude > published.diagnostics.peak_duty) {
            published.diagnostics.peak_duty = magnitude;
        }
        portEXIT_CRITICAL(&sample_lock);
    }
    if (!state->readback_logged && now_us - motion->started_us >= DRIVE_READBACK_AFTER_US) {
        log_drive_readback(state->readback_available, duty, encoder->count, sample->vbuf_mv);
        state->readback_logged = true;
    }
    return ESP_OK;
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
    config.pwm_freq_hz = 8000;  /* Same left H2 module as the Nutcracker hardware test. */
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
        int64_t last_motion_us = 0;
        return_drive_t return_drive = {
            .readback_available = enable_drive_readback(),
        };
        mosaico_drive_gen_telemetry_t sample;
        while ((err = mosaico_drive_gen_read(drive, &sample)) == ESP_OK) {
            const int64_t now_us = esp_timer_get_time();
            portENTER_CRITICAL(&sample_lock);
            const bool enabled = published.input_enabled;
            portEXIT_CRITICAL(&sample_lock);
            if (!attached) {
                /* Every BSP handle starts a new raw count. Preserve the displayed position. */
                encoder.enabled = false;
                crank_encoder_sample(&encoder, sample.encoder_count, enabled);
                attached = true;
                last_motion_us = now_us;
                ESP_LOGI(TAG, "H2 encoder ready in HARVEST mode");
            } else {
                const int64_t previous = encoder.count;
                const int64_t count = crank_encoder_sample(&encoder, sample.encoder_count, enabled);
                if (!enabled) {
                    last_motion_us = now_us;
                } else if (count != previous) {
                    last_motion_us = now_us;
                    if (!motion_reported) {
                        ESP_LOGI(TAG, "H2 encoder moved: count=%" PRId64 ", forward polarity=%d",
                                 count, encoder.direction);
                        motion_reported = true;
                    }
                }
            }
            const bool quiet = now_us - last_motion_us >= QUIET_BEFORE_RETURN_US;
            portENTER_CRITICAL(&sample_lock);
            published.count = encoder.count;
            published.direction = encoder.direction;
            published.sampled_at_us = now_us;
            published.quiet = quiet;
            portEXIT_CRITICAL(&sample_lock);
            err = update_return(drive, &return_drive, &encoder, now_us, &sample, quiet);
            if (err != ESP_OK) {
                break;
            }
            vTaskDelay(poll_ticks);
        }

        if (return_drive.driving || return_drive.motion.stage == CRANK_RETURN_PAUSE) {
            stop_with_fault("crank sample or driver unavailable");
        }
        portENTER_CRITICAL(&sample_lock);
        published.sampled_at_us = 0;
        published.requested_at_us = 0;
        portEXIT_CRITICAL(&sample_lock);
        ESP_LOGW(TAG, "H2 crank unavailable: %s", esp_err_to_name(err));
        release_crank(drive);
        vTaskDelay(pdMS_TO_TICKS(REOPEN_DELAY_MS));
    }
}

esp_err_t app_crank_start(void)
{
    if (crank_task != NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    portENTER_CRITICAL(&sample_lock);
    published.polling_started = true;
    portEXIT_CRITICAL(&sample_lock);

    const esp_timer_create_args_t timer_config = {
        .callback = check_drive_deadline,
        .name = "crank_watchdog",
    };
    esp_err_t err = esp_timer_create(&timer_config, &drive_watchdog);
    if (err != ESP_OK) {
        return err;
    }
    err = esp_timer_start_periodic(drive_watchdog, POLL_MS * 1000);
    if (err != ESP_OK) {
        (void)esp_timer_delete(drive_watchdog);
        return err;
    }
    if (xTaskCreate(poll_crank, "app_crank", TASK_STACK_BYTES, NULL, TASK_PRIORITY, &crank_task) != pdPASS) {
        (void)esp_timer_stop(drive_watchdog);
        (void)esp_timer_delete(drive_watchdog);
        return ESP_ERR_NO_MEM;
    }
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_rpc_register(CRANK_SERVICE_ID, READ_STATUS_METHOD_ID, read_status_rpc, NULL));
    return ESP_OK;
}
