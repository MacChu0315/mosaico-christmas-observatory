// SPDX-License-Identifier: Apache-2.0
#include "startup_trace.h"
#include "crank_return.h"

#include <inttypes.h>
#include <stdio.h>

void startup_trace_sample(startup_trace_t *t, const trace_sample_t *s, uint32_t attempt)
{
    if (s->next_duty && !s->probes && (!t->count || t->attempt != attempt)) {
        t->start_us = s->now_us;
        t->attempt = attempt;
        t->round = s->round;
        t->slot = s->slot;
        t->sign = s->sign;
        t->count = 0;
        t->capturing = true;
    }
    if (!t->capturing) {
        return;
    }
    startup_point_t *p = &t->points[t->count++];
    p->elapsed_us = s->now_us - t->start_us;
    p->raw = s->raw;
    p->position = s->position;
    p->mv = s->mv;
    p->pwm = s->next_duty;
    t->capturing = p->elapsed_us < STARTUP_WINDOW_US && t->count < STARTUP_CAPACITY;
}

size_t startup_trace_json(const startup_trace_t *t, char *out, size_t capacity)
{
    int n = snprintf(out, capacity,
                     "{\"reverse_motor\":%s,\"attempt\":%" PRIu32 ",\"round\":%" PRIu32
                     ",\"slot\":%u,\"sign\":%d,\"capturing\":%s,"
                     "\"fields\":[\"us\",\"raw\",\"position\",\"mv\",\"next_pwm\"],\"samples\":[",
                     CRANK_REVERSE_MOTOR ? "true" : "false", t->attempt, t->round, t->slot, t->sign,
                     t->capturing ? "true" : "false");
    if (n < 0 || (size_t)n >= capacity) {
        return 0;
    }
    size_t used = n;
    for (unsigned i = 0; i < t->count; ++i) {
        const startup_point_t *p = &t->points[i];
        n = snprintf(out + used, capacity - used, "%s[%" PRId64 ",%" PRId64 ",%" PRId64 ",%d,%d]",
                     i ? "," : "", p->elapsed_us, p->raw, p->position, p->mv, p->pwm);
        if (n < 0 || (size_t)n >= capacity - used) {
            return 0;
        }
        used += n;
    }
    if (capacity - used < 3) {
        return 0;
    }
    out[used++] = ']';
    out[used++] = '}';
    out[used] = 0;
    return used;
}
