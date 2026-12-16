// SPDX-License-Identifier: Apache-2.0
#include "app_crank.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

#include "bsp/subboard.h"
#include "crank_discovery.h"
#include "crank_encoder.h"
#include "crank_return.h"
#include "crank_supply.h"
#include "trace_store.h"
#include "startup_trace.h"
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
    READ_STARTUP_METHOD_ID = 7,
    REOPEN_DELAY_MS = 500,
    TASK_STACK_BYTES = 4096,
    TASK_PRIORITY = 4,
};

static const char *TAG = "app_crank";
static TaskHandle_t crank_task;
static round_trace_t trace;
static startup_trace_t startup;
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
    int64_t reveal_target;
    uint32_t round;
    app_observation_phase_t phase;
    app_observation_encounter_t encounter;
    int64_t requested_at_us;
    int64_t drive_deadline_us;
    crank_diagnostics_t diagnostics;
    crank_supply_t supply;
    gpio_num_t command_gpio;
    mosaico_module_mgr_slot_t slot;
    bool polling_started;
    bool input_enabled;
    int direction;
    bool quiet;
    bool faulted;
} published = {
    .command_gpio = GPIO_NUM_NC,
    .slot = MOSAICO_MODULE_MGR_SLOT_AUTO,
};

typedef struct {
    crank_return_t motion;
    int64_t suspended_us;
    int16_t applied_duty;
    bool driving;
    gpio_num_t command_gpio;
    gpio_num_t pwm1_gpio;
    gpio_num_t pwm2_gpio;
    bool readback_available;
    bool readback_logged;
} return_drive_t;

static esp_err_t read_startup_rpc(const esp_iris_rpc_request_t *request,
                                  uint8_t *response, size_t capacity, size_t *size, void *ctx)
{
    (void)ctx;
    if (request->payload_size) {
        return ESP_ERR_INVALID_SIZE;
    }
    startup_trace_t *snapshot = malloc(sizeof(*snapshot));
    if (!snapshot) {
        return ESP_ERR_NO_MEM;
    }
    portENTER_CRITICAL(&sample_lock);
    *snapshot = startup;
    portEXIT_CRITICAL(&sample_lock);
    *size = startup_trace_json(snapshot, (char *)response, capacity);
    free(snapshot);
    return *size ? ESP_OK : ESP_ERR_INVALID_SIZE;
}

static esp_err_t read_status_rpc(const esp_iris_rpc_request_t *request,
                                 uint8_t *response, size_t capacity, size_t *size, void *ctx)
{
    (void)ctx;
    if (request->payload_size != 0) {
        return ESP_ERR_INVALID_SIZE;
    }
    portENTER_CRITICAL(&sample_lock);
    const crank_diagnostics_t diag = published.diagnostics;
    const crank_supply_t supply = published.supply;
    const int64_t count = published.count;
    const int64_t sampled_at_us = published.sampled_at_us;
    const int64_t target = published.return_target;
    const bool quiet = published.quiet;
    const bool driving = published.drive_deadline_us > 0;
    const bool requested = published.requested_at_us > 0;
    const bool enabled = published.input_enabled;
    const int direction = published.direction;
    const mosaico_module_mgr_slot_t slot = published.slot;
    portEXIT_CRITICAL(&sample_lock);
    const int64_t sample_age_us = sampled_at_us > 0 ? esp_timer_get_time() - sampled_at_us : -1;
    const char *slot_name = slot == MOSAICO_MODULE_MGR_SLOT_AUTO ? "none" : mosaico_module_mgr_slot_to_name(slot);
    const int written = snprintf((char *)response, capacity,
                                 "{\"slot\":\"%s\",\"profile\":\"v1.0\",\"vbuf_now_mv\":%d,\"vbuf_max_mv\":%d,"
                                 "\"enabled\":%s,\"direction\":%d,\"count\":%" PRId64 ",\"sample_age_us\":%" PRId64 ",\"quiet\":%s,"
                                 "\"requested\":%s,\"driving\":%s,\"target\":%" PRId64 ",\"attempts\":%" PRIu32 ","
                                 "\"start_count\":%" PRId64 ",\"stop_count\":%" PRId64 ",\"returned\":%s,\"fault\":\"%s\","
                                 "\"readback_valid\":%s,\"readback_count\":%" PRId64 ",\"duty_permille\":%d,"
                                 "\"peak_duty_permille\":%d,\"vbuf_mv\":%d,"
                                 "\"paused\":%s,\"probes\":%u,\"manual_only\":%s,"
                                 "\"drive_cmd\":%d,\"pwm1_high\":%d,\"pwm2_high\":%d,\"pwm_samples\":%d}",
                                 slot_name, supply.latest_mv, supply.max_mv, enabled ? "true" : "false",
                                 direction, count, sample_age_us, quiet ? "true" : "false",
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
    /* Before startup the logical coordinate is zero. Afterwards require live crank samples. */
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

static void phase_changed(void *ctx, const app_observation_snapshot_t *state)
{
    (void)ctx;
    portENTER_CRITICAL(&sample_lock);
    published.round = state->round_index;
    published.phase = state->phase;
    published.encounter = state->encounter;
    if (state->phase == APP_OBSERVATION_PHASE_REVEAL) {
        published.reveal_target = state->return_target_count;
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
        .phase_changed = phase_changed,
    };
    return &platform;
}

static void latch_fault_locked(const char *reason)
{
    if (published.command_gpio != GPIO_NUM_NC) {
        (void)gpio_set_level(published.command_gpio, 0);
    }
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
        ESP_LOGE(TAG, "Crank return stopped: output lease expired");
    }
}

static void stop_with_fault(const char *reason)
{
    portENTER_CRITICAL(&sample_lock);
    latch_fault_locked(reason);
    portEXIT_CRITICAL(&sample_lock);
    ESP_LOGW(TAG, "Crank return stopped: %s", reason);
}

static void bind_drive_pins(return_drive_t *state, mosaico_module_mgr_slot_t slot)
{
    /* Use the same canonical pin mapping as the BSP motor driver. */
    const bsp_subboard_slot_t side = (bsp_subboard_slot_t)slot;
    state->command_gpio = bsp_subboard_map_gpio(side, GPIO_NUM_48);
    state->pwm1_gpio = bsp_subboard_map_gpio(side, GPIO_NUM_13);
    state->pwm2_gpio = bsp_subboard_map_gpio(side, GPIO_NUM_12);
    state->readback_available = gpio_input_enable(state->command_gpio) == ESP_OK &&
                                gpio_input_enable(state->pwm1_gpio) == ESP_OK &&
                                gpio_input_enable(state->pwm2_gpio) == ESP_OK;
    portENTER_CRITICAL(&sample_lock);
    published.command_gpio = state->command_gpio;
    published.slot = slot;
    portEXIT_CRITICAL(&sample_lock);
}

static void log_drive_readback(const return_drive_t *state, int16_t duty, int64_t count, int vbuf_mv)
{
    int pwm1_high = -1;
    int pwm2_high = -1;
    int command = -1;
    if (state->readback_available) {
        enum { SPACING_US = 7 };
        pwm1_high = 0;
        pwm2_high = 0;
        command = gpio_get_level(state->command_gpio);
        for (unsigned i = 0; i < DRIVE_READBACK_SAMPLES; ++i) {
            pwm1_high += gpio_get_level(state->pwm1_gpio) != 0;
            pwm2_high += gpio_get_level(state->pwm2_gpio) != 0;
            esp_rom_delay_us(SPACING_US);
        }
    }
    portENTER_CRITICAL(&sample_lock);
    published.diagnostics.readback_valid = state->readback_available;
    published.diagnostics.readback_count = count;
    published.diagnostics.duty = duty;
    published.diagnostics.vbuf_mv = vbuf_mv;
    published.diagnostics.command_level = command;
    published.diagnostics.pwm1_high = pwm1_high;
    published.diagnostics.pwm2_high = pwm2_high;
    portEXIT_CRITICAL(&sample_lock);
    ESP_LOGI(TAG, "Crank return output: duty=%d count=%" PRId64 " VBUF=%d mV CMD=%d PWM-high=%d/%d of %d",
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
    /* A/B image: change only the return curve. The BSP still identifies
     * the real hardware and maps the active connector as usual. */
    motion->v12_profile = false;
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
            ESP_LOGI(TAG, "Crank return %s at count=%" PRId64, exhausted ? "needs manual return" : "paused", encoder->count);
        }
        if (at_target) {
            portENTER_CRITICAL(&sample_lock);
            published.diagnostics.returned = true;
            published.diagnostics.stop_count = encoder->count;
            portEXIT_CRITICAL(&sample_lock);
            ESP_LOGI(TAG, "Crank returned to target: count=%" PRId64, encoder->count);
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
        ESP_LOGI(TAG, "Crank return %s: count=%" PRId64 ", target=%" PRId64,
                 motion->stage == CRANK_RETURN_PROBE ? "probe" : "started", encoder->count, target);
    } else if (previous_stage == CRANK_RETURN_PROBE && motion->stage == CRANK_RETURN_RUN) {
        ESP_LOGI(TAG, "Crank return resumed: count=%" PRId64, encoder->count);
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
        ESP_LOGE(TAG, "Crank return stopped: output lease expired");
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
        log_drive_readback(state, duty, encoder->count, sample->vbuf_mv);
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
            ESP_LOGW(TAG, "Crank release failed: %s", esp_err_to_name(err));
            last_error = err;
        }
        vTaskDelay(pdMS_TO_TICKS(REOPEN_DELAY_MS));
    }
}

/* This task owns the BSP handle and publishes only the cumulative UI count. */
static void poll_crank(void *arg)
{
    (void)arg;
    const TickType_t poll_ticks = pdMS_TO_TICKS(POLL_MS) > 0 ? pdMS_TO_TICKS(POLL_MS) : 1;
    ESP_LOGI(TAG, "Return profile: v1.0 baseline, voltage check enabled, reverse_motor=%d", CRANK_REVERSE_MOTOR);
    crank_encoder_t encoder = {0};
    esp_err_t last_open_error = ESP_OK;

    for (;;) {
        mosaico_drive_gen_handle_t drive = NULL;
        esp_err_t err = crank_open(&drive);
        if (err != ESP_OK) {
            if (err != last_open_error) {
                ESP_LOGW(TAG, "Crank unavailable: %s", esp_err_to_name(err));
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
        return_drive_t return_drive = {0};
        mosaico_drive_gen_telemetry_t sample;
        while ((err = mosaico_drive_gen_read(drive, &sample)) == ESP_OK) {
            const int64_t now_us = esp_timer_get_time();
            portENTER_CRITICAL(&sample_lock);
            const bool enabled = published.input_enabled;
            portEXIT_CRITICAL(&sample_lock);
            const bool new_handle = !attached;
            if (!attached) {
                /* Every BSP handle starts a new raw count. Preserve the displayed position. */
                bind_drive_pins(&return_drive, sample.slot);
                mosaico_module_mgr_info_t info;
                const esp_err_t status = mosaico_module_mgr_get_info(sample.slot, &info);
                if (status == ESP_OK && info.descriptor_state == MOSAICO_MODULE_DESCRIPTOR_VALID) {
                    ESP_LOGI(TAG, "Crank module id=0x%04x hw=0x%04x sw=0x%04x",
                             info.eeprom.board_id, info.eeprom.hw_version, info.eeprom.sw_version);
                } else {
                    ESP_LOGW(TAG, "Crank descriptor unavailable: %s",
                             status == ESP_OK ? "invalid descriptor" : esp_err_to_name(status));
                }
                encoder.enabled = false;
                crank_encoder_sample(&encoder, sample.encoder_count, enabled);
                attached = true;
                last_motion_us = now_us;
                ESP_LOGI(TAG, "Encoder ready in HARVEST mode: slot=%s", mosaico_module_mgr_slot_to_name(sample.slot));
            } else {
                const int64_t previous = encoder.count;
                const int64_t count = crank_encoder_sample(&encoder, sample.encoder_count, enabled);
                if (!enabled) {
                    last_motion_us = now_us;
                } else if (count != previous) {
                    last_motion_us = now_us;
                    if (!motion_reported) {
                        ESP_LOGI(TAG, "Crank encoder moved: count=%" PRId64 ", forward polarity=%d",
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
            const bool trip = !crank_supply_sample(&published.supply, sample.vbuf_mv) && !published.faulted;
            if (trip) {
                latch_fault_locked("VBUF estimate out of range");
                published.requested_at_us = 0;
            }
            portEXIT_CRITICAL(&sample_lock);
            if (trip) {
                ESP_LOGE(TAG, "Motor disabled until restart: VBUF estimate %d mV", sample.vbuf_mv);
            }
            err = update_return(drive, &return_drive, &encoder, now_us, &sample, quiet);
            if (err != ESP_OK) {
                break;
            }
            /* The ADC/encoder pair precedes this iteration's PWM update.
             * Attribute the displacement to the preceding interval. */
            const bool starting = !trace.previous_duty && return_drive.applied_duty;
            const int64_t tick_us = starting ? esp_timer_get_time() : now_us;
            trace_sample_t point = {
                .raw = sample.encoder_count, .position = encoder.count,
                .now_us = tick_us, .mv = sample.vbuf_mv, .sign = encoder.direction,
                .slot = sample.slot, .attached = new_handle,
                .probes = return_drive.motion.probes,
                .stalled = return_drive.motion.stop == CRANK_RETURN_STALLED,
                .next_duty = return_drive.applied_duty,
            };
            portENTER_CRITICAL(&sample_lock);
            point.round = published.round;
            point.phase = published.phase;
            point.encounter = published.encounter;
            point.target = published.requested_at_us ? published.return_target : published.reveal_target;
            point.fault = published.diagnostics.fault;
            startup_trace_sample(&startup, &point, published.diagnostics.attempts);
            portEXIT_CRITICAL(&sample_lock);
            if (round_trace_sample(&trace, &point) != TRACE_NONE) {
                trace_store_submit(&trace.record);
            }
            vTaskDelay(poll_ticks);
        }

        if (return_drive.driving || return_drive.motion.stage == CRANK_RETURN_PAUSE) {
            stop_with_fault("crank sample or driver unavailable");
        }
        if (round_trace_disconnect(&trace, esp_err_to_name(err), esp_timer_get_time()) != TRACE_NONE) {
            trace_store_submit(&trace.record);
        }
        portENTER_CRITICAL(&sample_lock);
        published.drive_deadline_us = 0;
        startup.capturing = false;
        published.command_gpio = GPIO_NUM_NC;
        published.slot = MOSAICO_MODULE_MGR_SLOT_AUTO;
        published.sampled_at_us = 0;
        published.requested_at_us = 0;
        portEXIT_CRITICAL(&sample_lock);
        ESP_LOGW(TAG, "Crank unavailable: %s", esp_err_to_name(err));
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
    ESP_ERROR_CHECK_WITHOUT_ABORT(trace_store_start(&trace, CRANK_SERVICE_ID));
    if (xTaskCreate(poll_crank, "app_crank", TASK_STACK_BYTES, NULL, TASK_PRIORITY, &crank_task) != pdPASS) {
        (void)esp_timer_stop(drive_watchdog);
        (void)esp_timer_delete(drive_watchdog);
        return ESP_ERR_NO_MEM;
    }
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_rpc_register(CRANK_SERVICE_ID, READ_STATUS_METHOD_ID, read_status_rpc, NULL));
    ESP_ERROR_CHECK_WITHOUT_ABORT(esp_iris_rpc_register(CRANK_SERVICE_ID, READ_STARTUP_METHOD_ID, read_startup_rpc, NULL));
    return ESP_OK;
}
