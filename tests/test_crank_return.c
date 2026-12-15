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

static void check_start_assist(int sign)
{
    crank_return_t assisted = { .v12_profile = true };
    crank_return_t original = {0};
    crank_return_t near_home = assisted;
    crank_return_t nudged = assisted;
    for (int us = 0; us < 250000; us += 10000) {
        const int base = crank_return_duty(&original, us, 3101, 582, sign, 0) * sign;
        const int duty = crank_return_duty(&assisted, us, 3101, 582, sign, 0) * sign;
        assert(base <= 480);
        if (us < 80000) {
            assert(duty == (us / 10000 + 1) * 60);
        } else if (us >= 220000) {
            assert(duty == base);
        } else {
            assert(duty > 480 && duty <= 600);
        }
        assert(crank_return_duty(&near_home, us, 200, 0, sign, 0) * sign <= 480);
        const int count = us == 180000 ? 3100 : 3101;
        const int nudged_duty = crank_return_duty(&nudged, us, count, 582, sign, 0) * sign;
        if (us == 90000 || us == 170000) {
            assert(nudged_duty == 600);
        }
        if (us >= 180000) {
            assert(nudged_duty <= 480);
        }
    }
    assert(crank_return_duty(&assisted, 250000, 3101, 582, sign, 0) == 0);
    assert(assisted.stage == CRANK_RETURN_PAUSE);
    for (int us = 850000; us < 950000; us += 10000) {
        assert(crank_return_duty(&assisted, us, 3101, 582, sign, 0) * sign <= 200);
    }
    crank_return_t started = { .v12_profile = true };
    for (int us = 0; us <= 170000; us += 10000) {
        crank_return_duty(&started, us, 3101, 582, sign, 0);
    }
    assert(crank_return_duty(&started, 180000, 3097, 582, sign, 100) * sign == 240);
    assert(crank_return_duty(&started, 190000, 3089, 582, sign, 1501) == 0);
    assert(started.stop == CRANK_RETURN_OVERSPEED);
}

static void check_last_turn(int sign)
{
    crank_return_t state = { .v12_profile = true };
    for (int i = 0; i < 20; ++i) {
        crank_return_duty(&state, i * 10000, 5124 - i * 8, 2604, sign, 800);
    }
    assert(state.moving);
    assert(crank_return_duty(&state, 2600000, 2737, 2604, sign, 500) == sign * 240);
    assert(crank_return_duty(&state, 2700000, 2634, 2604, sign, 600) == sign * 180);
    assert(crank_return_duty(&state, 2750000, 2604, 2604, sign, 400) == 0);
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
    check_start_assist(1);
    check_start_assist(-1);
    check_last_turn(1);
    check_last_turn(-1);
    check_motion_faults();
    check_interrupted_return(1);
    check_interrupted_return(-1);
    check_persistent_obstruction();
    check_probe_limits();
    check_timeout_while_moving();
    puts("PASS: H2 startup, interruption, bounded probes, resumption, arrival, wrong-way, speed and timeout");
    return 0;
}
