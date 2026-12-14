// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Portable, single-owner model; lifecycle and timing contracts: ../README.md. */
typedef struct app_observation app_observation_t;

typedef enum {
    APP_OBSERVATION_OK = 0,
    APP_OBSERVATION_INVALID_ARGUMENT,
    APP_OBSERVATION_NO_MEMORY,
    APP_OBSERVATION_COUNT_RANGE,
} app_observation_status_t;

typedef enum {
    APP_OBSERVATION_PHASE_OBSERVE = 0,
    APP_OBSERVATION_PHASE_REVEAL,
    APP_OBSERVATION_PHASE_RETURN,
    APP_OBSERVATION_PHASE_SETTLE,
} app_observation_phase_t;

typedef enum {
    APP_OBSERVATION_ENCOUNTER_ASTEROID = 0,
    APP_OBSERVATION_ENCOUNTER_SANTA,
    APP_OBSERVATION_ENCOUNTER_CAT_BOX,
    APP_OBSERVATION_ENCOUNTER_ASTRONAUT_FISHING,
    APP_OBSERVATION_ENCOUNTER_ASTEROID_CRATERED,
    APP_OBSERVATION_ENCOUNTER_ASTEROID_SHARD,
    APP_OBSERVATION_ENCOUNTER_ASTEROID_SLAB,
    APP_OBSERVATION_ENCOUNTER_ASTEROID_CRACKED,
    APP_OBSERVATION_ENCOUNTER_ASTEROID_BINARY,
    APP_OBSERVATION_ENCOUNTER_ASTEROID_CLUSTER,
    APP_OBSERVATION_ENCOUNTER_SNAIL_ASTEROID,
    APP_OBSERVATION_ENCOUNTER_MOON_COOKIE,
    APP_OBSERVATION_ENCOUNTER_COUNT,
} app_observation_encounter_t;

typedef struct {
    uint32_t counts_per_observation; /**< Positive encoder counts, default 2520. */
    uint32_t asteroid_reveal_ms;     /**< Positive duration in ms, default 3500. */
    uint32_t santa_reveal_ms;        /**< Positive duration in ms, default 5000. */
    uint32_t settle_ms;              /**< Positive duration in ms, default 700. */
    uint32_t seed;                   /**< Repeating a seed reproduces the discovery order. */
} app_observation_config_t;

enum { APP_OBSERVATION_GIFT_MS = 1750 };

/** Value copy; all encoder counts use the platform's signed cumulative units. */
typedef struct {
    app_observation_phase_t phase;
    app_observation_encounter_t encounter;
    uint32_t round_index;       /**< Zero-based; wraps modulo 2^32. */
    float zoom01;              /**< Normalized zoom, inclusive range 0..1. */
    uint32_t zoom_counts;      /**< Effective counts, 0..counts_per_observation. */
    uint32_t gift_ms;          /**< Visible gift animation time accumulated during OBSERVE. */
    uint64_t phase_elapsed_ms; /**< Time since entry; saturates at UINT64_MAX. */
    uint64_t total_elapsed_ms; /**< Time since reset; saturates at UINT64_MAX. */
    bool encoder_bound;
    int64_t last_encoder_count;
    bool return_requested;    /**< Timed reveal finished or already returning. Never authorizes motor output. */
    int64_t return_target_count; /**< Current count minus effective zoom counts. */
    float target_zoom01;      /**< Visual depth of this discovery, independent of the motor target. */
    int16_t target_dx_px;     /**< Horizontal offset at maximum zoom, in screen pixels. */
    int16_t target_dy_px;     /**< Vertical offset at maximum zoom, positive downwards. */
} app_observation_snapshot_t;

/** Fill defaults; returns INVALID_ARGUMENT for NULL. */
app_observation_status_t app_observation_default_config(app_observation_config_t *config);

/** Create with copied config, or defaults if config is NULL.
 * out_handle must point to NULL. Failure leaves that slot unchanged. */
app_observation_status_t app_observation_create(const app_observation_config_t *config,
                                                app_observation_t **out_handle);

/** Free and clear the owned handle; repeated destruction of NULL succeeds. */
app_observation_status_t app_observation_destroy(app_observation_t **handle);

/** Restart round zero and all timers; preserve config and unbind the encoder. */
app_observation_status_t app_observation_reset(app_observation_t *handle);

/** Rebase the encoder without moving zoom or advancing any timer. */
app_observation_status_t app_observation_bind_encoder(app_observation_t *handle,
                                                      int64_t encoder_count);

/** Advance by elapsed_ms and sample cumulative encoder_count.
 * The first sample binds without movement. return_authorized permits timed
 * return. Physical reverse motion can leave REVEAL early without drive permission.
 * Invalid input leaves all model state unchanged. See README for timing rules. */
app_observation_status_t app_observation_update(app_observation_t *handle,
                                                int64_t encoder_count,
                                                uint32_t elapsed_ms,
                                                bool return_authorized);

/** Copy current state; both arguments are required, output unchanged on error. */
app_observation_status_t app_observation_get_snapshot(const app_observation_t *handle,
                                                      app_observation_snapshot_t *out_snapshot);

#ifdef __cplusplus
}
#endif
