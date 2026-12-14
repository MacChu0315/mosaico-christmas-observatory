// SPDX-License-Identifier: Apache-2.0
#include "crank_return.h"

#include <assert.h>
#include <stdio.h>

static void check_motion(int direction)
{
    crank_return_t state = {0};
    assert(crank_return_duty(&state, 10000, 800, 0, 0, 0) == 0);
    assert(crank_return_duty(&state, 20000, 800, 0, direction, 0) == direction * 40);
    for (int i = 1; i < 16; ++i) {
        const int16_t duty = crank_return_duty(&state, 20000 + i * 10000, 800 - i * 10, 0, direction, -1000);
        assert(duty * direction > 0 && duty * direction <= 240);
    }
    assert(crank_return_duty(&state, 180000, 1, 0, direction, -800) == direction * 120);
    assert(crank_return_duty(&state, 190000, -4, 0, direction, -500) == 0);
    assert(state.stop == CRANK_RETURN_OK);
}

static void check_starting_friction(void)
{
    crank_return_t state = {0};
    for (int i = 1; i <= 12; ++i) {
        assert(crank_return_duty(&state, i * 10000, 800, 0, -1, 0) == -i * 40);
    }
    assert(!state.moving);
    assert(crank_return_duty(&state, 130000, 797, 0, -1, 0) == -480);
    assert(crank_return_duty(&state, 140000, 796, 0, -1, 0) == -240);
    assert(state.moving);
    assert(crank_return_duty(&state, 380000, 796, 0, -1, 0) == -240);
    assert(crank_return_duty(&state, 390000, 796, 0, -1, 0) == 0);
    assert(state.stage == CRANK_RETURN_PAUSE && state.stop == CRANK_RETURN_OK);
}

static void check_motion_faults(void)
{
    crank_return_t stalled = {0};
    assert(crank_return_duty(&stalled, 10000, 500, 0, 1, 0) > 0);
    assert(crank_return_duty(&stalled, 259999, 497, 0, 1, 0) > 0);
    assert(crank_return_duty(&stalled, 260000, 498, 0, 1, 0) == 0);
    assert(stalled.stage == CRANK_RETURN_PAUSE && stalled.stop == CRANK_RETURN_OK);
    assert(crank_return_duty(&stalled, 270000, 400, 0, 1, 0) == 0);

    crank_return_t wrong_way = {0};
    assert(crank_return_duty(&wrong_way, 10000, 500, 0, -1, 0) < 0);
    assert(crank_return_duty(&wrong_way, 20000, 512, 0, -1, 120) == 0);
    assert(wrong_way.stop == CRANK_RETURN_WRONG_WAY);

    crank_return_t overspeed = {0};
    assert(crank_return_duty(&overspeed, 10000, 500, 0, 1, 0) > 0);
    assert(crank_return_duty(&overspeed, 20000, 450, 0, 1, -1501) == 0);
    assert(overspeed.stop == CRANK_RETURN_OVERSPEED);
}

static void check_interrupted_return(int sign)
{
    crank_return_t state = {0};
    assert(crank_return_duty(&state, 0, 6284, 3765, sign, 0) * sign > 0);
    assert(crank_return_duty(&state, 1000000, 5142, 3765, sign, 900) * sign > 0);
    assert(crank_return_duty(&state, 1250000, 5142, 3765, sign, 0) == 0);
    assert(state.stage == CRANK_RETURN_PAUSE && state.duty == 0);
    assert(crank_return_duty(&state, 1849999, 5142, 3765, sign, 0) == 0);
    for (int i = 0; i < 10; ++i) {
        const int duty = crank_return_duty(&state, 1850000 + i * 10000, 5142, 3765, sign, 0);
        assert(duty * sign > 0 && duty * sign <= 200);
    }
    assert(crank_return_duty(&state, 1950000, 5142, 3765, sign, 0) == 0);
    assert(state.stage == CRANK_RETURN_PAUSE);
    assert(crank_return_duty(&state, 2750000, 5142, 3765, sign, 0) * sign > 0);
    assert(state.stage == CRANK_RETURN_PROBE && state.probes == 2);
    assert(crank_return_duty(&state, 2790000, 5138, 3765, sign, 100) * sign > 0);
    assert(state.stage == CRANK_RETURN_RUN && state.stop == CRANK_RETURN_OK);
    assert(crank_return_duty(&state, 3800000, 3765, 3765, sign, 500) == 0);
    assert(state.stop == CRANK_RETURN_OK);
}

static void check_persistent_obstruction(void)
{
    crank_return_t state = {0};
    unsigned drive_samples = 0;
    for (int us = 0; us < 10000000; us += 10000) {
        int duty = crank_return_duty(&state, us, 500, 0, 1, 0);
        if (us >= 250000 && duty != 0) {
            assert(state.stage == CRANK_RETURN_PROBE && duty <= 200);
            ++drive_samples;
        }
    }
    assert(drive_samples == 40 && state.probes == 4);
    assert(state.stop == CRANK_RETURN_STALLED && state.duty == 0);
    assert(crank_return_duty(&state, 10000000, 400, 0, 1, 0) == 0);
}

static void check_probe_limits(void)
{
    crank_return_t state = {0};
    assert(crank_return_duty(&state, 0, 500, 0, 1, 0) > 0);
    assert(crank_return_duty(&state, 50000, 450, 0, 1, -200) > 0);
    assert(crank_return_duty(&state, 60000, 465, 15, 1, 200) == 0);
    assert(state.stage == CRANK_RETURN_PAUSE);
    assert(crank_return_duty(&state, 660000, 465, 15, 1, 0) > 0);
    assert(crank_return_duty(&state, 670000, 463, 15, 1, -200) > 0);
    assert(state.stage == CRANK_RETURN_PROBE);
    assert(crank_return_duty(&state, 680000, 461, 15, 1, -200) > 0);
    assert(state.stage == CRANK_RETURN_RUN);
    assert(crank_return_duty(&state, 9000000, 460, 15, 1, 0) == 0);
    assert(state.stop == CRANK_RETURN_STALLED);

    crank_return_t near_home = {0};
    assert(crank_return_duty(&near_home, 0, 70, 60, 1, 0) > 0);
    assert(crank_return_duty(&near_home, 250000, 70, 60, 1, 0) == 0);
    assert(crank_return_duty(&near_home, 850000, 60, 60, 1, 0) == 0);
    assert(near_home.probes == 0);
}

static void check_timeout_while_moving(void)
{
    crank_return_t state = {0};
    for (int i = 0; i < 90; ++i) {
        assert(crank_return_duty(&state, 10000 + i * 100000, 500 - i * 4, 0, 1, -40) > 0);
    }
    assert(crank_return_duty(&state, 9010000, 140, 0, 1, -40) == 0);
    assert(state.stop == CRANK_RETURN_TIMEOUT);
}

int main(void)
{
    check_motion(1);
    check_motion(-1);
    check_starting_friction();
    check_motion_faults();
    check_interrupted_return(1);
    check_interrupted_return(-1);
    check_persistent_obstruction();
    check_probe_limits();
    check_timeout_while_moving();
    puts("PASS: H2 startup, interruption, bounded probes, resumption, arrival, wrong-way, speed and timeout");
    return 0;
}
