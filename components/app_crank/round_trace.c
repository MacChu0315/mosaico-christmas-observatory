// SPDX-License-Identifier: Apache-2.0
#include "round_trace.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *round_trace_result(unsigned result)
{
    static const char *const names[] = { "pending", "returned", "manual", "stalled", "fault", "disconnected" };
    return result < sizeof(names) / sizeof(names[0]) ? names[result] : "unknown";
}

void round_trace_init(round_trace_t *t, uint64_t boot, uint32_t reset, uint32_t last_seq)
{
    memset(t, 0, sizeof(*t));
    t->record.boot = boot;
    t->record.reset = reset;
    t->record.seq = last_seq;
}

static void snapshot_start(round_trace_t *t, const trace_sample_t *s)
{
    trace_record_t *r = &t->record;
    r->start_ms = (uint32_t)(s->now_us / 1000);
    r->start = s->position;
    r->target = s->target;
    r->before_mv = s->mv;
    r->free_counts = t->free_counts;
    r->powered_counts = t->powered_counts;
    r->gaps = t->gaps;
    r->slot = s->slot;
    r->sign = s->sign;
    t->start_us = s->now_us;
}

static void begin_round(round_trace_t *t, const trace_sample_t *s)
{
    trace_record_t *r = &t->record;
    const uint32_t seq = r->seq + 1;
    const uint64_t boot = r->boot;
    const uint32_t reset = r->reset;
    memset(r, 0, sizeof(*r));
    r->seq = seq;
    r->boot = boot;
    r->reset = reset;
    r->round = s->round;
    r->encounter = s->encounter;
    r->delay_ms = r->elapsed_ms = r->after_ms = TRACE_MISSING;
    r->min_mv = r->max_mv = r->end_mv = r->after_mv = TRACE_MISSING;
    snapshot_start(t, s);
    t->tracking = t->active = true;
    t->ending = false;
}

static void end_round(round_trace_t *t, trace_result_t result, int64_t pos, int mv,
                      const char *fault, int64_t now)
{
    trace_record_t *r = &t->record;
    r->result = result;
    r->stop = pos;
    r->end_mv = mv;
    r->elapsed_ms = (int32_t)((now - t->start_us) / 1000);
    if (fault) {
        snprintf(r->fault, sizeof(r->fault), "%s", fault);
    }
    t->end_us = now;
    t->ending = true;
}

trace_event_t round_trace_disconnect(round_trace_t *t, const char *reason, int64_t now_us)
{
    if (t->have_raw && t->gaps < UINT8_MAX) {
        ++t->gaps;
    }
    t->have_raw = false;
    t->previous_duty = 0;
    if (!t->active) {
        return TRACE_NONE;
    }
    if (!t->ending) {
        end_round(t, TRACE_LOST, t->record.stop, TRACE_MISSING, reason, now_us);
    }
    t->active = false;
    return TRACE_FINISHED;
}

trace_event_t round_trace_sample(round_trace_t *t, const trace_sample_t *s)
{
    trace_record_t *r = &t->record;
    const int previous = t->previous_duty;
    t->previous_duty = s->next_duty;
    /* Read raw edges even while the album or opening freezes logical zoom.
     * A new handle has its own zero. Never integrate across a lost sample. */
    if (t->have_raw && !s->attached) {
        const uint64_t distance = s->raw >= t->last_raw ? (uint64_t)s->raw - (uint64_t)t->last_raw :
                                  (uint64_t)t->last_raw - (uint64_t)s->raw;
        if (previous) {
            t->powered_counts += distance;
        } else {
            t->free_counts += distance;
        }
    }
    t->last_raw = s->raw;
    t->have_raw = true;

    if (t->active && t->ending) {
        if (s->now_us - t->end_us < TRACE_SETTLE_US && s->round == r->round) {
            return TRACE_NONE;
        }
        r->after_mv = s->mv;
        r->after_ms = (int32_t)((s->now_us - t->end_us) / 1000);
        t->active = false;
        return TRACE_FINISHED;
    }
    if (s->phase == APP_OBSERVATION_PHASE_OBSERVE) {
        return TRACE_NONE;
    }
    const bool new_round = !t->tracking || r->round != s->round;
    if (new_round) {
        begin_round(t, s);
    }
    if (!t->active) {
        return TRACE_NONE;
    }
    r->stop = s->position;
    if (previous) {
        if (r->min_mv == TRACE_MISSING || s->mv < r->min_mv) {
            r->min_mv = s->mv;
        }
        if (r->max_mv == TRACE_MISSING || s->mv > r->max_mv) {
            r->max_mv = s->mv;
        }
        /* Credit only displacement observed during a powered segment. */
        if (!r->moved && t->segment_start > s->position &&
                (uint64_t)t->segment_start - (uint64_t)s->position >= 4) {
            r->moved = true;
            r->delay_ms = (int32_t)((s->now_us - t->start_us) / 1000);
            r->launch_pwm = previous;
        }
    }
    if (s->next_duty) {
        if (!previous) {
            if (!r->starts) {
                snapshot_start(t, s);
            }
            t->segment_start = s->position;
            if (r->starts < UINT8_MAX) {
                ++r->starts;
            }
        }
        if (abs(s->next_duty) > abs(r->peak_pwm)) {
            r->peak_pwm = s->next_duty;
        }
        r->target = s->target;
    }
    if (s->probes > r->probes) {
        r->probes = s->probes;
    }
    if (s->fault) {
        end_round(t, TRACE_FAULT, s->position, s->mv, s->fault, s->now_us);
    } else if (s->stalled) {
        end_round(t, TRACE_STALLED, s->position, s->mv, NULL, s->now_us);
    } else if (previous && !s->next_duty && s->position <= r->target) {
        end_round(t, TRACE_RETURNED, s->position, s->mv, NULL, s->now_us);
    } else if (s->phase == APP_OBSERVATION_PHASE_SETTLE && !s->next_duty) {
        end_round(t, TRACE_MANUAL, s->position, s->mv, NULL, s->now_us);
    }
    return new_round ? TRACE_SAVE : TRACE_NONE;
}
