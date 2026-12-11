// SPDX-License-Identifier: Apache-2.0
#include "app_observation.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define DEFAULT_COUNTS_PER_OBSERVATION UINT32_C(2520)
#define DEFAULT_ASTEROID_REVEAL_MS UINT32_C(3500)
#define DEFAULT_SANTA_REVEAL_MS UINT32_C(5000)
#define CAT_BOX_REVEAL_MS UINT32_C(5000)
#define ASTRONAUT_FISHING_REVEAL_MS UINT32_C(5000)
#define DEFAULT_SETTLE_MS UINT32_C(700)

static const app_observation_encounter_t encounter_order[] = {
    APP_OBSERVATION_ENCOUNTER_ASTEROID,
    APP_OBSERVATION_ENCOUNTER_SANTA,
    APP_OBSERVATION_ENCOUNTER_CAT_BOX,
    APP_OBSERVATION_ENCOUNTER_ASTRONAUT_FISHING,
};

struct app_observation {
    app_observation_config_t config;
    app_observation_snapshot_t state;
};

static bool config_is_valid(const app_observation_config_t *config)
{
    return config->counts_per_observation > 0 &&
           config->asteroid_reveal_ms > 0 &&
           config->santa_reveal_ms > 0 &&
           config->settle_ms > 0;
}

static bool count_is_valid(const app_observation_t *handle, int64_t count)
{
    /* Reserve enough lower headroom for an exactly representable return target. */
    return count >= INT64_MIN + (int64_t)handle->config.counts_per_observation;
}

static uint64_t advance_time(uint64_t current, uint32_t elapsed_ms)
{
    return UINT64_MAX - current < elapsed_ms ? UINT64_MAX : current + elapsed_ms;
}

static uint32_t reveal_duration(const app_observation_t *handle)
{
    switch (handle->state.encounter) {
    case APP_OBSERVATION_ENCOUNTER_ASTEROID:
        return handle->config.asteroid_reveal_ms;
    case APP_OBSERVATION_ENCOUNTER_SANTA:
        return handle->config.santa_reveal_ms;
    case APP_OBSERVATION_ENCOUNTER_CAT_BOX:
        return CAT_BOX_REVEAL_MS;
    case APP_OBSERVATION_ENCOUNTER_ASTRONAUT_FISHING:
        return ASTRONAUT_FISHING_REVEAL_MS;
    default:
        return UINT32_MAX;
    }
}

static void enter_phase(app_observation_t *handle, app_observation_phase_t phase)
{
    handle->state.phase = phase;
    handle->state.phase_elapsed_ms = 0;
}

static void refresh_derived_state(app_observation_t *handle)
{
    app_observation_snapshot_t *state = &handle->state;
    state->zoom01 = (float)state->zoom_counts / (float)handle->config.counts_per_observation;
    state->return_requested = state->phase == APP_OBSERVATION_PHASE_RETURN ||
                              (state->phase == APP_OBSERVATION_PHASE_REVEAL &&
                               state->phase_elapsed_ms >= reveal_duration(handle));
    state->return_target_count = state->encoder_bound ?
                                 state->last_encoder_count - (int64_t)state->zoom_counts : 0;
}

static void move_zoom(app_observation_t *handle, int64_t previous, int64_t current,
                      bool allow_forward)
{
    app_observation_snapshot_t *state = &handle->state;
    if (current > previous && allow_forward) {
        /* Unsigned subtraction avoids overflow even across signed-count extremes. */
        uint64_t magnitude = (uint64_t)current - (uint64_t)previous;
        uint32_t remaining = handle->config.counts_per_observation - state->zoom_counts;
        state->zoom_counts += magnitude >= remaining ? remaining : (uint32_t)magnitude;
    } else if (current < previous) {
        uint64_t magnitude = (uint64_t)previous - (uint64_t)current;
        state->zoom_counts -= magnitude >= state->zoom_counts ?
                              state->zoom_counts : (uint32_t)magnitude;
    }
}

app_observation_status_t app_observation_default_config(app_observation_config_t *config)
{
    if (config == NULL) {
        return APP_OBSERVATION_INVALID_ARGUMENT;
    }
    *config = (app_observation_config_t) {
        .counts_per_observation = DEFAULT_COUNTS_PER_OBSERVATION,
        .asteroid_reveal_ms = DEFAULT_ASTEROID_REVEAL_MS,
        .santa_reveal_ms = DEFAULT_SANTA_REVEAL_MS,
        .settle_ms = DEFAULT_SETTLE_MS,
    };
    return APP_OBSERVATION_OK;
}

app_observation_status_t app_observation_create(const app_observation_config_t *config,
                                                app_observation_t **out_handle)
{
    if (out_handle == NULL || *out_handle != NULL) {
        return APP_OBSERVATION_INVALID_ARGUMENT;
    }
    app_observation_config_t selected;
    if (config == NULL) {
        (void)app_observation_default_config(&selected);
    } else {
        selected = *config;
    }
    if (!config_is_valid(&selected)) {
        return APP_OBSERVATION_INVALID_ARGUMENT;
    }
    app_observation_t *handle = malloc(sizeof(*handle));
    if (handle == NULL) {
        return APP_OBSERVATION_NO_MEMORY;
    }
    handle->config = selected;
    (void)app_observation_reset(handle);
    *out_handle = handle;
    return APP_OBSERVATION_OK;
}

app_observation_status_t app_observation_destroy(app_observation_t **handle)
{
    if (handle == NULL) {
        return APP_OBSERVATION_INVALID_ARGUMENT;
    }
    free(*handle);
    *handle = NULL;
    return APP_OBSERVATION_OK;
}

app_observation_status_t app_observation_reset(app_observation_t *handle)
{
    if (handle == NULL) {
        return APP_OBSERVATION_INVALID_ARGUMENT;
    }
    memset(&handle->state, 0, sizeof(handle->state));
    handle->state.phase = APP_OBSERVATION_PHASE_OBSERVE;
    handle->state.encounter = encounter_order[0];
    return APP_OBSERVATION_OK;
}

app_observation_status_t app_observation_bind_encoder(app_observation_t *handle,
                                                      int64_t encoder_count)
{
    if (handle == NULL) {
        return APP_OBSERVATION_INVALID_ARGUMENT;
    }
    if (!count_is_valid(handle, encoder_count)) {
        return APP_OBSERVATION_COUNT_RANGE;
    }
    handle->state.encoder_bound = true;
    handle->state.last_encoder_count = encoder_count;
    refresh_derived_state(handle);
    return APP_OBSERVATION_OK;
}

app_observation_status_t app_observation_update(app_observation_t *handle,
                                                int64_t encoder_count,
                                                uint32_t elapsed_ms,
                                                bool return_authorized)
{
    if (handle == NULL) {
        return APP_OBSERVATION_INVALID_ARGUMENT;
    }
    if (!count_is_valid(handle, encoder_count)) {
        return APP_OBSERVATION_COUNT_RANGE;
    }
    app_observation_snapshot_t *state = &handle->state;
    int64_t previous = state->encoder_bound ? state->last_encoder_count : encoder_count;
    state->encoder_bound = true;
    state->last_encoder_count = encoder_count;
    state->total_elapsed_ms = advance_time(state->total_elapsed_ms, elapsed_ms);
    state->phase_elapsed_ms = advance_time(state->phase_elapsed_ms, elapsed_ms);

    /* A transition starts at this sample. Its new phase receives no retroactive time. */
    switch (state->phase) {
    case APP_OBSERVATION_PHASE_OBSERVE:
        move_zoom(handle, previous, encoder_count, true);
        if (state->zoom_counts == handle->config.counts_per_observation) {
            enter_phase(handle, APP_OBSERVATION_PHASE_REVEAL);
        }
        break;
    case APP_OBSERVATION_PHASE_REVEAL:
        if (state->phase_elapsed_ms >= reveal_duration(handle) && return_authorized) {
            enter_phase(handle, APP_OBSERVATION_PHASE_RETURN);
        }
        break;
    case APP_OBSERVATION_PHASE_RETURN:
        move_zoom(handle, previous, encoder_count, false);
        if (state->zoom_counts == 0) {
            enter_phase(handle, APP_OBSERVATION_PHASE_SETTLE);
        }
        break;
    case APP_OBSERVATION_PHASE_SETTLE:
        if (state->phase_elapsed_ms >= handle->config.settle_ms) {
            state->round_index++;
            const size_t encounters = sizeof(encounter_order) / sizeof(encounter_order[0]);
            state->encounter = encounter_order[state->round_index % encounters];
            enter_phase(handle, APP_OBSERVATION_PHASE_OBSERVE);
        }
        break;
    }
    refresh_derived_state(handle);
    return APP_OBSERVATION_OK;
}

app_observation_status_t app_observation_get_snapshot(const app_observation_t *handle,
                                                      app_observation_snapshot_t *out_snapshot)
{
    if (handle == NULL || out_snapshot == NULL) {
        return APP_OBSERVATION_INVALID_ARGUMENT;
    }
    *out_snapshot = handle->state;
    return APP_OBSERVATION_OK;
}
