// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_gsp.h"
#include "app_observation.h"
typedef struct app_telescope *app_telescope_handle_t;
/* Non-blocking callbacks run on the UI owner. Return permission is explicit. */
typedef struct {
    bool (*sample_encoder)(void *, int64_t *, bool *);
    void (*command_return)(void *, bool, int64_t);
    uint64_t (*clock_ms)(void *);
    void *ctx;
    uint32_t seed; /**< Reproducible Host sequence. Device uses hardware randomness. */
    void (*set_input_enabled)(void *ctx, bool enabled);
    bool (*take_album_press)(void *ctx);
    uint16_t initial_seen;
    void (*save_seen)(void *ctx, uint16_t seen);
    /** Optional phase notification. Copy needed fields before returning. */
    void (*phase_changed)(void *ctx, const app_observation_snapshot_t *state);
} app_telescope_platform_t;
typedef struct {
    app_observation_snapshot_t observation;
    esp_gsp_err_t last_error;
    unsigned frames_sent, frames_skipped;
    uint16_t seen;
    bool album_open;
} app_telescope_snapshot_t;
/* ui outlives controller; out points to NULL. NULL platform disables input/output. */
esp_gsp_err_t app_telescope_create(esp_gsp_handle_t ui, const app_telescope_platform_t *platform,
                                   app_telescope_handle_t *out);
esp_gsp_err_t app_telescope_read(app_telescope_handle_t handle, app_telescope_snapshot_t *out);
/* Quiesce dispatch first. Failure retains handle/resources for retry. */
esp_gsp_err_t app_telescope_destroy(app_telescope_handle_t *handle);
