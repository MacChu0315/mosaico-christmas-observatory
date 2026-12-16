// SPDX-License-Identifier: Apache-2.0
#include "round_trace.h"
#include "crank_return.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static trace_event_t step(round_trace_t *trace, trace_sample_t *s, int64_t at_ms, int64_t count, int pwm, int mv)
{
    s->now_us = at_ms * 1000;
    s->position = count;
    s->raw = s->sign * count;
    s->next_duty = pwm;
    s->mv = mv;
    return round_trace_sample(trace, s);
}

static void check_turns_and_start(void)
{
    round_trace_t t;
    round_trace_init(&t, 101, 1, 40);
    trace_sample_t s = { .sign = -1, .target = 3580, .slot = 1 };
    /* Actual Dec 16 trace: two manual returns, then the first powered return.
     * Count the absolute distance between observed positions, not net zoom. */
    int positions[] = {0, 2728, 4262, 1698, 1323, 3853, 4926, 2404, 2330, 4974, 6100};
    for (unsigned i = 0; i < sizeof(positions) / sizeof(positions[0]); ++i) {
        step(&t, &s, 10 * i, positions[i], 0, 810);
    }
    s.phase = APP_OBSERVATION_PHASE_REVEAL;
    s.round = 2;
    s.encounter = APP_OBSERVATION_ENCOUNTER_SANTA;
    assert(step(&t, &s, 110, 6100, 0, 811) == TRACE_SAVE);
    assert(t.record.seq == 41 && t.record.result == TRACE_PENDING && t.record.boot == 101);
    s.phase = APP_OBSERVATION_PHASE_RETURN;
    step(&t, &s, 4000, 6100, -40, 832);
    step(&t, &s, 4100, 6100, -320, 842);
    step(&t, &s, 4110, 6096, -240, 844);
    assert(t.record.launch_pwm == -320 && t.record.delay_ms == 110);
    step(&t, &s, 6790, 3580, 0, 843);
    assert(t.record.free_counts == 17170 && t.record.powered_counts == 0);
    assert(t.powered_counts == 2520 && t.record.starts == 1);
    s.phase = APP_OBSERVATION_PHASE_SETTLE;
    assert(step(&t, &s, 6989, 3574, 0, 850) == TRACE_NONE);
    assert(step(&t, &s, 6990, 3574, 0, 852) == TRACE_FINISHED);
    assert(t.record.result == TRACE_RETURNED && t.record.stop == 3580);
    assert(t.record.before_mv == 832 && t.record.min_mv == 842 && t.record.max_mv == 844);
    assert(t.record.end_mv == 843 && t.record.after_mv == 852 && t.record.after_ms == 200);
    assert(t.record.peak_pwm == -320 && t.record.elapsed_ms == 2790);
    assert(step(&t, &s, 7200, 3574, 0, 862) == TRACE_NONE);
    s.round++;
    s.phase = APP_OBSERVATION_PHASE_REVEAL;
    assert(step(&t, &s, 9100, 6870, 0, 875) == TRACE_SAVE);
    assert(t.record.seq == 42 && t.record.powered_counts == 2520 && !t.record.moved);
}

static void check_stall(int direction)
{
    round_trace_t t;
    round_trace_init(&t, 102, 3, 41);
    trace_sample_t s = { .sign = direction, .target = 1038, .phase = APP_OBSERVATION_PHASE_REVEAL };
    crank_return_t motor = {0};
    step(&t, &s, 0, 3558, 0, 546);
    s.phase = APP_OBSERVATION_PHASE_RETURN;
    unsigned finished = 0;
    for (int ms = 3500; ms < 9000; ms += 10) {
        int pwm = crank_return_duty(&motor, ms * 1000, 3558, 1038, direction, 0);
        s.probes = motor.probes;
        s.stalled = motor.stop == CRANK_RETURN_STALLED;
        finished += step(&t, &s, ms, 3558, pwm, 564) == TRACE_FINISHED;
    }
    const trace_record_t *r = &t.record;
    assert(finished == 1 && r->result == TRACE_STALLED && r->probes == 4);
    assert(r->start == r->stop && r->delay_ms == -1 && r->launch_pwm == 0 && r->starts == 5);
    assert(r->peak_pwm == direction * 480 && r->seq == 42 && r->reset == 3);
    s.phase = APP_OBSERVATION_PHASE_SETTLE;
    step(&t, &s, 10000, 1038, 0, 600);
    assert(r->result == TRACE_STALLED && r->stop == 3558);
}

static void check_manual_fault_and_disconnect(void)
{
    round_trace_t t;
    round_trace_init(&t, 105, 1, 42);
    trace_sample_t s = { .sign = 1, .phase = APP_OBSERVATION_PHASE_REVEAL };
    step(&t, &s, 100, 2520, 0, 600);
    s.phase = APP_OBSERVATION_PHASE_SETTLE;
    step(&t, &s, 250, 0, 0, 618);
    assert(step(&t, &s, 460, 0, 0, 620) == TRACE_FINISHED);
    assert(t.record.result == TRACE_MANUAL && !t.record.starts && t.record.min_mv == -1);
    s.round++;
    s.phase = APP_OBSERVATION_PHASE_REVEAL;
    step(&t, &s, 1300, 2520, 0, 640);
    assert(round_trace_disconnect(&t, "unplug", 1400000) == TRACE_FINISHED);
    assert(t.record.result == TRACE_LOST && t.record.after_mv == -1);
    uint64_t edges = t.free_counts;
    s.attached = true;
    step(&t, &s, 2000, -15000, 0, 805);
    assert(t.free_counts == edges && t.gaps == 1);
    s.attached = false;
    s.round++;
    s.fault = "VBUF estimate out of range";
    step(&t, &s, 4100, 1500, 0, 5920);
    assert(step(&t, &s, 4300, 1500, 0, 887) == TRACE_FINISHED);
    assert(t.record.result == TRACE_FAULT && strcmp(t.record.fault, s.fault) == 0 && t.record.gaps == 1);
}

int main(void)
{
    check_turns_and_start();
    check_stall(1);
    check_stall(-1);
    check_manual_fault_and_disconnect();
    puts("PASS: round traces, signed launch, manual travel, 4 probes, disconnect and voltage faults");
}
