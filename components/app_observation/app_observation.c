// SPDX-License-Identifier: Apache-2.0
#include "app_observation.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define DEFAULT_COUNTS_PER_OBSERVATION UINT32_C(2520)
#define DEFAULT_ASTEROID_REVEAL_MS UINT32_C(3500)
#define DEFAULT_SANTA_REVEAL_MS UINT32_C(5000)
#define SHORT_REVEAL_MS UINT32_C(7500)
#define ASTRONAUT_FISHING_REVEAL_MS UINT32_C(8000)
#define DEFAULT_SETTLE_MS UINT32_C(700)
#define MANUAL_RETURN_COUNTS UINT32_C(4)

#define RARE_PERCENT 24U
#define ENCOUNTER_BIT(id) (UINT32_C(1) << APP_OBSERVATION_ENCOUNTER_ ## id)
#define RARE_MASK (ENCOUNTER_BIT(SANTA) | ENCOUNTER_BIT(CAT_BOX) | ENCOUNTER_BIT(ASTRONAUT_FISHING) | \
                   ENCOUNTER_BIT(SNAIL_ASTEROID) | ENCOUNTER_BIT(MOON_COOKIE))
#define COMMON_MASK (((UINT32_C(1) << APP_OBSERVATION_ENCOUNTER_COUNT) - 1) & ~RARE_MASK)

struct app_observation {
    app_observation_config_t config;
    app_observation_snapshot_t state;
    int64_t reveal_peak;
    uint32_t rng;
    float depth_bias;
    uint32_t common_left;
    uint32_t rare_left;
    bool found_santa;
};

static unsigned draw(uint32_t *rng, unsigned limit)
{
    uint32_t x = *rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *rng = x;
    return (unsigned)(((uint64_t)x * limit) >> 32);
}

static void place_target(app_observation_t *handle)
{
    /* Independent of the encounter deck. Four-pixel steps keep LCD updates aligned. */
    app_observation_snapshot_t *state = &handle->state;
    uint32_t rng = handle->config.seed * UINT32_C(0x85ebca6b) + (state->round_index + 1U) * UINT32_C(0x9e3779b9);
    if (!rng) {
        rng = 1;
    }
    const int horizontal = (int)draw(&rng, 17) - 8;
    const int vertical = (int)draw(&rng, 17) - 8;
    const int timing = (int)draw(&rng, 17) - 8;
    state->target_dx_px = 4 * horizontal;
    state->target_dy_px = 4 * vertical;
    /* Lower discoveries tend to come into focus later. */
    handle->depth_bias = 0.005f * (timing - vertical);
}

static app_observation_encounter_t next_encounter(app_observation_t *handle)
{
    const uint32_t previous = UINT32_C(1) << handle->state.encounter;
    const bool guaranteed = !handle->found_santa && handle->state.round_index >= 2;
    const bool rare = guaranteed || (!(previous & RARE_MASK) && draw(&handle->rng, 100) < RARE_PERCENT);
    uint32_t *remaining = rare ? &handle->rare_left : &handle->common_left;
    if (!*remaining) {
        *remaining = rare ? RARE_MASK : COMMON_MASK;
    }
    uint32_t choices = *remaining & ~previous;
    if (rare && !handle->found_santa) {
        choices = ENCOUNTER_BIT(SANTA);
        handle->found_santa = true;
    }
    unsigned skip = draw(&handle->rng, __builtin_popcount(choices));
    while (skip > 0) {
        choices &= choices - 1;
        --skip;
    }
    const unsigned selected = __builtin_ctz(choices);
    *remaining &= ~(UINT32_C(1) << selected);
    return (app_observation_encounter_t)selected;
}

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

static uint64_t reveal_duration(const app_observation_t *handle)
{
    switch (handle->state.encounter) {
    case APP_OBSERVATION_ENCOUNTER_SANTA:
        return (uint64_t)handle->config.santa_reveal_ms + APP_OBSERVATION_GIFT_MS - handle->state.gift_ms;
    case APP_OBSERVATION_ENCOUNTER_CAT_BOX:
    case APP_OBSERVATION_ENCOUNTER_SNAIL_ASTEROID:
    case APP_OBSERVATION_ENCOUNTER_MOON_COOKIE:
        return SHORT_REVEAL_MS;
    case APP_OBSERVATION_ENCOUNTER_ASTRONAUT_FISHING:
        return ASTRONAUT_FISHING_REVEAL_MS;
    default:
        return handle->config.asteroid_reveal_ms;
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
    /* The same count gives the same depth in both directions. Both endpoints stay exact. */
    const float zoom = state->zoom01;
    state->target_zoom01 = zoom + handle->depth_bias * 4.0f * zoom * (1.0f - zoom);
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
    handle->state.encounter = APP_OBSERVATION_ENCOUNTER_ASTEROID;
    place_target(handle);
    handle->rng = handle->config.seed ? handle->config.seed : 1;
    handle->common_left = COMMON_MASK & ~ENCOUNTER_BIT(ASTEROID);
    handle->rare_left = RARE_MASK;
    handle->found_santa = false;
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
    handle->reveal_peak = encoder_count;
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
        /* The elapsed interval belongs to the previously visible position. */
        if (state->encounter == APP_OBSERVATION_ENCOUNTER_SANTA && state->target_zoom01 >= 0.68f) {
            const uint32_t left = APP_OBSERVATION_GIFT_MS - state->gift_ms;
            state->gift_ms += elapsed_ms < left ? elapsed_ms : left;
        }
        move_zoom(handle, previous, encoder_count, true);
        if (state->zoom_counts == handle->config.counts_per_observation) {
            handle->reveal_peak = encoder_count;
            enter_phase(handle, APP_OBSERVATION_PHASE_REVEAL);
        }
        break;
    case APP_OBSERVATION_PHASE_REVEAL: {
        if (encoder_count > handle->reveal_peak) {
            handle->reveal_peak = encoder_count;
        }
        /* Accumulate slow reverse turns across samples and include the first
         * edges once the change exceeds encoder jitter. */
        const uint64_t reverse = (uint64_t)handle->reveal_peak - (uint64_t)encoder_count;
        if (reverse >= MANUAL_RETURN_COUNTS || reverse >= state->zoom_counts) {
            move_zoom(handle, handle->reveal_peak, encoder_count, false);
            enter_phase(handle, state->zoom_counts ? APP_OBSERVATION_PHASE_RETURN : APP_OBSERVATION_PHASE_SETTLE);
        } else if (state->phase_elapsed_ms >= reveal_duration(handle) && return_authorized) {
            enter_phase(handle, APP_OBSERVATION_PHASE_RETURN);
        }
        break;
    }
    case APP_OBSERVATION_PHASE_RETURN:
        move_zoom(handle, previous, encoder_count, false);
        if (state->zoom_counts == 0) {
            enter_phase(handle, APP_OBSERVATION_PHASE_SETTLE);
        }
        break;
    case APP_OBSERVATION_PHASE_SETTLE:
        if (state->phase_elapsed_ms >= handle->config.settle_ms) {
            state->round_index++;
            state->encounter = next_encounter(handle);
            place_target(handle);
            state->gift_ms = 0;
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
