// SPDX-License-Identifier: Apache-2.0
#include "crank_encoder.h"
#include "crank_return.h"
#include "startup_trace.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check_direction(int sign, int relationship)
{
    crank_encoder_t encoder = {0};
    crank_return_t motor = {0};
    startup_trace_t t = {0};
    trace_sample_t s = { .round = 3, .slot = 1, .sign = sign, .mv = 930 };
    const bool correct = relationship == (CRANK_REVERSE_MOTOR ? 1 : -1);
    crank_encoder_sample(&encoder, 0, true);
    s.raw = sign * 3554;
    assert(crank_encoder_sample(&encoder, s.raw, true) == 3554);
    assert(encoder.direction == sign);
    /* Synthetic movement between the two known endpoints of the 60 ms fault. */
    const int edges[] = {0, 0, 1, 1, 4, 11};
    for (unsigned i = 0; i < 300; ++i) {
        s.now_us = 19261000 + i * 10000;
        s.position = crank_encoder_sample(&encoder, s.raw, true);
        s.next_duty = crank_return_duty(&motor, s.now_us, s.position, 1034, encoder.direction, 0);
        startup_trace_sample(&t, &s, 1);
        if (s.next_duty) {
            int delta = i < 6 ? edges[i] : 10;
            s.raw += (s.next_duty > 0 ? 1 : -1) * relationship * delta;
        }
    }
    assert(t.count == 11 && !t.capturing && t.points[10].elapsed_us == 100000);
    assert(t.points[0].position == 3554 && t.points[0].raw == sign * 3554);
    assert(t.points[0].pwm == (CRANK_REVERSE_MOTOR ? -40 : 40) * sign);
    assert(t.points[6].elapsed_us == 60000);
    if (correct) {
        assert(t.points[6].position == 3537 && t.points[6].pwm);
        assert(s.position <= 1034 && motor.stop == CRANK_RETURN_OK);
    } else {
        assert(t.points[6].position == 3571 && !t.points[6].pwm);
        assert(motor.stop == CRANK_RETURN_WRONG_WAY && motor.probes == 0);
        assert(!s.next_duty && !t.points[10].pwm);
    }
}

static void check_capture(void)
{
    static char json[1500];
    startup_trace_t t = {0};
    trace_sample_t s = { .round = 5, .raw = -210, .position = 210, .sign = -1, .mv = 900 };
    startup_trace_sample(&t, &s, 0);
    assert(startup_trace_json(&t, json, sizeof(json)) && strstr(json, "\"samples\":[]"));
    s.next_duty = -40;
    startup_trace_sample(&t, &s, 1);
    s.now_us = 60000;
    s.raw = -227;
    s.position = 227;
    s.next_duty = 0;
    startup_trace_sample(&t, &s, 1);
    assert(t.capturing);
    s.raw = -231;
    s.position = 231;
    s.now_us = 105111;
    startup_trace_sample(&t, &s, 1);
    assert(t.count == 3 && !t.capturing);
    s.probes = 1;
    s.now_us += 600000;
    s.next_duty = -40;
    startup_trace_sample(&t, &s, 1);
    assert(t.count == 3 && t.points[2].pwm == 0);
    size_t len = startup_trace_json(&t, json, sizeof(json));
    assert(len == strlen(json) && strstr(json, "[60000,-227,227,900,0],[105111,-231,231,900,0]"));
    assert(strstr(json, CRANK_REVERSE_MOTOR ? "\"reverse_motor\":true" : "\"reverse_motor\":false"));
    assert(startup_trace_json(&t, json, len) == 0);
    assert(startup_trace_json(&t, json, len + 1) == len);
    puts(json);
    s.probes = 0;
    for (int i = 0; i < 16; ++i) {
        s.now_us += 1000;
        startup_trace_sample(&t, &s, 2);
    }
    assert(t.count == STARTUP_CAPACITY && !t.capturing && t.attempt == 2);
    assert(t.points[0].raw == -231 && t.points[0].elapsed_us == 0);
}

int main(void)
{
    check_capture();
    for (int sign = -1; sign <= 1; sign += 2) {
        check_direction(sign, 1);
        check_direction(sign, -1);
    }
    puts("PASS: direction, cutoff, coast, probes, capacity and restart");
    return 0;
}
