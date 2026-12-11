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
    RETURN_TIMEOUT_US = 9000000,
};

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
    if (count < state->furthest_count &&
            (uint64_t)state->furthest_count - (uint64_t)count >= MIN_PROGRESS_COUNTS) {
        state->furthest_count = count;
        state->progress_us = now_us;
        state->moving = true;
    }
    if (now_us - state->started_us >= RETURN_TIMEOUT_US) {
        state->stop = CRANK_RETURN_TIMEOUT;
    } else if (count > state->furthest_count &&
               (uint64_t)count - (uint64_t)state->furthest_count >= WRONG_WAY_COUNTS) {
        state->stop = CRANK_RETURN_WRONG_WAY;
    } else if (shaft_speed_cps > MAX_SPEED_CPS || shaft_speed_cps < -MAX_SPEED_CPS) {
        state->stop = CRANK_RETURN_OVERSPEED;
    } else if (now_us - state->progress_us >= STALL_US) {
        state->stop = CRANK_RETURN_STALLED;
    }
    if (state->stop != CRANK_RETURN_OK) {
        state->duty = 0;
        return 0;
    }

    const uint64_t remaining = (uint64_t)count - (uint64_t)target;
    const unsigned distance = remaining < SLOWDOWN_COUNTS ? (unsigned)remaining : SLOWDOWN_COUNTS;
    /* Overcome static friction only until the first measured reverse movement. */
    const unsigned maximum = state->moving ? RUN_MAX_DUTY : START_MAX_DUTY;
    const unsigned rise = state->moving ? RUN_DUTY_RISE_PER_SAMPLE : START_DUTY_RISE_PER_SAMPLE;
    const unsigned desired = MIN_DUTY + distance * (maximum - MIN_DUTY) / SLOWDOWN_COUNTS;
    const unsigned ramp = state->duty + rise;
    state->duty = desired < ramp ? desired : ramp;
    return (int16_t)((int)state->duty * forward_sign);
}
