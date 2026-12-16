// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stddef.h>
#include "round_trace.h"

enum { STARTUP_WINDOW_US = 100000, STARTUP_CAPACITY = 12 };

typedef struct {
    int64_t elapsed_us, raw, position;
    int mv, pwm;
} startup_point_t;

/* RAM only. Keep the first start, including any coast after a fast cutoff. */
typedef struct {
    startup_point_t points[STARTUP_CAPACITY];
    int64_t start_us;
    uint32_t attempt, round;
    unsigned count, slot;
    int sign;
    bool capturing;
} startup_trace_t;

void startup_trace_sample(startup_trace_t *trace, const trace_sample_t *sample, uint32_t attempt);
size_t startup_trace_json(const startup_trace_t *trace, char *out, size_t capacity);
