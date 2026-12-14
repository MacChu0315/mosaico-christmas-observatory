// SPDX-License-Identifier: Apache-2.0
#include "discovery_animation.h"

#include <assert.h>
#include <stdio.h>

int main(void)
{
    app_observation_snapshot_t s = { .encounter = APP_OBSERVATION_ENCOUNTER_ASTEROID };
    s.total_elapsed_ms = 7999;
    assert(discovery_frame(&s) == 191);
    s.phase = APP_OBSERVATION_PHASE_RETURN;
    ++s.total_elapsed_ms;
    assert(discovery_frame(&s) == 0);

    s.encounter = APP_OBSERVATION_ENCOUNTER_SANTA;
    s.phase = APP_OBSERVATION_PHASE_OBSERVE;
    s.gift_ms = 1750;
    assert(discovery_frame(&s) == 41);
    s.phase = APP_OBSERVATION_PHASE_REVEAL;
    assert(discovery_frame(&s) == 42);
    s.gift_ms = 1000;
    s.phase_elapsed_ms = 749;
    assert(discovery_frame(&s) == 41);
    s.phase_elapsed_ms = 750;
    assert(discovery_frame(&s) == 42);
    s.phase_elapsed_ms = UINT64_MAX;
    assert(discovery_frame(&s) == 159);
    s.phase = APP_OBSERVATION_PHASE_RETURN;
    s.phase_elapsed_ms = 0;
    assert(discovery_frame(&s) == 160);
    s.phase_elapsed_ms = 500;
    assert(discovery_frame(&s) == 172);
    s.phase_elapsed_ms = 1999;
    assert(discovery_frame(&s) == 207);
    s.phase_elapsed_ms = 2000;
    assert(discovery_frame(&s) == 172);

    const app_observation_encounter_t others[] = {
        APP_OBSERVATION_ENCOUNTER_CAT_BOX, APP_OBSERVATION_ENCOUNTER_ASTRONAUT_FISHING,
        APP_OBSERVATION_ENCOUNTER_SNAIL_ASTEROID, APP_OBSERVATION_ENCOUNTER_MOON_COOKIE,
    };
    for (unsigned i = 0; i < sizeof(others) / sizeof(others[0]); ++i) {
        s.encounter = others[i];
        s.phase = APP_OBSERVATION_PHASE_OBSERVE;
        assert(discovery_frame(&s) == 0);
        s.phase = APP_OBSERVATION_PHASE_REVEAL;
        s.phase_elapsed_ms = 0;
        assert(discovery_frame(&s) == (s.encounter == APP_OBSERVATION_ENCOUNTER_ASTRONAUT_FISHING ? 0U : 12U));
        s.phase_elapsed_ms = UINT64_MAX;
        assert(discovery_frame(&s) == 191);
        s.phase = APP_OBSERVATION_PHASE_RETURN;
        assert(discovery_frame(&s) == 191);
    }
    puts("PASS: v7 poses, visible gift time, hold and wave");
    return 0;
}
