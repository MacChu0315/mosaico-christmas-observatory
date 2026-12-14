// SPDX-License-Identifier: Apache-2.0
#include "crank_return.h"

enum {
    MIN_PROGRESS_COUNTS = 4,
    WRONG_WAY_COUNTS = 12,
    SLOWDOWN_COUNTS = 300,
    MIN_DUTY = 120,
    RUN_MAX_DUTY = 240,
    START_MAX_DUTY = 480,
    RUN_DUTY_RISE_PER_SAMPLE = 20,
    START_DUTY_RISE_PER_SAMPLE = 40,
    MAX_SPEED_CPS = 1500,
    STALL_US = 250000,
    FIRST_PAUSE_US = 600000,
    PROBE_PAUSE_US = 800000,
    PROBE_US = 100000,
    PROBE_LIMIT = 200,
    MAX_PROBES = 4,
    RETURN_TIMEOUT_US = 9000000,
};

static int16_t pause_return(crank_return_t *state, int64_t now_us)
{
    state->duty = 0;
    state->stage = CRANK_RETURN_PAUSE;
    if (state->probes >= MAX_PROBES) {
        state->stop = CRANK_RETURN_STALLED;
    }
    state->stage_until_us = now_us + (state->probes ? PROBE_PAUSE_US : FIRST_PAUSE_US);
    return 0;
}

int16_t crank_return_duty(crank_return_t *state, int64_t now_us, int64_t count,
                          int64_t target, int forward_sign, float shaft_speed_cps)
{
    if (state->stop != CRANK_RETURN_OK || count <= target || forward_sign == 0) {
        state->duty = 0;
        return 0;
    }
    if (!state->started) {
        state->started = true;
        state->started_us = now_us;
        state->progress_us = now_us;
        state->furthest_count = count;
    }
    if (now_us - state->started_us >= RETURN_TIMEOUT_US) {
        state->stop = state->probes || state->stage == CRANK_RETURN_PAUSE ? CRANK_RETURN_STALLED : CRANK_RETURN_TIMEOUT;
    } else if (shaft_speed_cps > MAX_SPEED_CPS || shaft_speed_cps < -MAX_SPEED_CPS) {
        state->stop = CRANK_RETURN_OVERSPEED;
    } else if (state->stage != CRANK_RETURN_PAUSE && count > state->furthest_count &&
               (uint64_t)count - (uint64_t)state->furthest_count >= WRONG_WAY_COUNTS) {
        /* A reversal after verified progress can be a hand taking over.
         * Wrong direction on initial start or during a probe is a fault. */
        if (state->moving && state->stage == CRANK_RETURN_RUN) {
            return pause_return(state, now_us);
        }
        state->stop = CRANK_RETURN_WRONG_WAY;
    }
    if (state->stop != CRANK_RETURN_OK) {
        state->duty = 0;
        return 0;
    }

    if (state->stage == CRANK_RETURN_PAUSE) {
        if (now_us < state->stage_until_us) {
            return 0;
        }
        state->stage = CRANK_RETURN_PROBE;
        state->stage_until_us = now_us + PROBE_US;
        state->furthest_count = count;
        ++state->probes;
    }
    if (count < state->furthest_count &&
            (uint64_t)state->furthest_count - (uint64_t)count >= MIN_PROGRESS_COUNTS) {
        state->furthest_count = count;
        state->progress_us = now_us;
        state->moving = true;
        state->stage = CRANK_RETURN_RUN;
    }
    if (state->stage == CRANK_RETURN_PROBE) {
        if (now_us >= state->stage_until_us) {
            return pause_return(state, now_us);
        }
    } else if (now_us - state->progress_us >= STALL_US) {
        return pause_return(state, now_us);
    }

    const uint64_t remaining = (uint64_t)count - (uint64_t)target;
    const unsigned distance = remaining < SLOWDOWN_COUNTS ? (unsigned)remaining : SLOWDOWN_COUNTS;
    /* Overcome static friction only until the first measured reverse movement. */
    const bool probing = state->stage == CRANK_RETURN_PROBE;
    const unsigned maximum = probing ? PROBE_LIMIT : (state->moving ? RUN_MAX_DUTY : START_MAX_DUTY);
    const unsigned rise = state->moving && !probing ? RUN_DUTY_RISE_PER_SAMPLE : START_DUTY_RISE_PER_SAMPLE;
    const unsigned desired = MIN_DUTY + distance * (maximum - MIN_DUTY) / SLOWDOWN_COUNTS;
    const unsigned ramp = state->duty + rise;
    state->duty = desired < ramp ? desired : ramp;
    return (int16_t)((int)state->duty * forward_sign);
}
