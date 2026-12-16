// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "app_observation.h"

enum { TRACE_COUNTS_PER_TURN = 840, TRACE_SETTLE_US = 200000, TRACE_MISSING = -1 };

typedef enum {
    TRACE_PENDING, TRACE_RETURNED, TRACE_MANUAL, TRACE_STALLED, TRACE_FAULT, TRACE_LOST
} trace_result_t;

/* A value-only record. No pointers, FreeRTOS handles or UI objects in NVS. */
typedef struct {
    uint64_t boot;
    uint64_t free_counts, powered_counts;
    int64_t start, target, stop;
    uint32_t seq, round, reset, start_ms;
    int32_t delay_ms, elapsed_ms, after_ms;
    int32_t before_mv, min_mv, max_mv, end_mv, after_mv;
    int16_t launch_pwm, peak_pwm;
    int8_t sign;
    uint8_t slot, encounter, result, probes, starts, moved, gaps;
    char fault[44];
} trace_record_t;

typedef struct {
    int64_t raw, position, target, now_us;
    int mv, next_duty, sign;
    uint32_t round;
    app_observation_phase_t phase;
    app_observation_encounter_t encounter;
    unsigned slot, probes;
    bool attached, stalled;
    const char *fault;
} trace_sample_t;

typedef struct {
    trace_record_t record;
    uint64_t free_counts, powered_counts;
    int64_t last_raw, start_us, end_us, segment_start;
    int previous_duty;
    bool tracking, active, ending, have_raw;
    uint8_t gaps;
} round_trace_t;

typedef enum { TRACE_NONE, TRACE_SAVE, TRACE_FINISHED } trace_event_t;

/* One owner, the encoder task. Read the record only on a returned event. */
void round_trace_init(round_trace_t *t, uint64_t boot, uint32_t reset, uint32_t last_seq);
trace_event_t round_trace_sample(round_trace_t *t, const trace_sample_t *s);
trace_event_t round_trace_disconnect(round_trace_t *t, const char *reason, int64_t now_us);
const char *round_trace_result(unsigned result);
