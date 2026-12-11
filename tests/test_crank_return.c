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
    assert(state.stop == CRANK_RETURN_STALLED);
}

static void check_motion_faults(void)
{
    crank_return_t stalled = {0};
    assert(crank_return_duty(&stalled, 10000, 500, 0, 1, 0) > 0);
    assert(crank_return_duty(&stalled, 259999, 497, 0, 1, 0) > 0);
    assert(crank_return_duty(&stalled, 260000, 498, 0, 1, 0) == 0);
    assert(stalled.stop == CRANK_RETURN_STALLED);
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
    check_timeout_while_moving();
    puts("PASS: H2 return startup, direction, deceleration, arrival, stall, wrong-way, speed and timeout");
    return 0;
}
