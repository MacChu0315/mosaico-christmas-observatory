// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stdint.h>
#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

#ifdef CONFIG_OBSERVATORY_REVERSE_MOTOR
enum { CRANK_REVERSE_MOTOR = 1 };
#else
enum { CRANK_REVERSE_MOTOR = 0 };
#endif

enum { CRANK_ASSIST_MAX_DUTY = 600 };

typedef enum {
    CRANK_RETURN_OK,
    CRANK_RETURN_STALLED,
    CRANK_RETURN_TIMEOUT,
    CRANK_RETURN_WRONG_WAY,
    CRANK_RETURN_OVERSPEED,
} crank_return_stop_t;

typedef enum {
    CRANK_RETURN_RUN,
    CRANK_RETURN_PAUSE,
    CRANK_RETURN_PROBE,
} crank_return_stage_t;

typedef struct {
    bool started;
    bool moving;
    bool v12_profile;
    bool displaced; /* Any movement cancels extra starting torque, even below the progress threshold. */
    int64_t started_us;
    int64_t progress_us;
    int64_t furthest_count;
    int64_t stage_until_us;
    unsigned probes;
    crank_return_stage_t stage;
    unsigned duty;
    crank_return_stop_t stop;
} crank_return_t;

/* Counts use the normalized observation direction. Only the signed motor command
 * depends on the configured motor-to-encoder relationship. */
int16_t crank_return_duty(crank_return_t *state, int64_t now_us, int64_t count,
                          int64_t target, int forward_sign, float shaft_speed_cps);
