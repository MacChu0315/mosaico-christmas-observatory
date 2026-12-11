// SPDX-License-Identifier: Apache-2.0
#include "discovery_animation.h"

#include <assert.h>
#include <stdio.h>

static void check_frame(app_observation_encounter_t encounter, app_observation_phase_t phase,
                        uint64_t elapsed, unsigned frame)
{
    const app_observation_snapshot_t observation = {
        .encounter = encounter, .phase = phase, .phase_elapsed_ms = elapsed,
    };
    const discovery_pose_t pose = discovery_animation_pose(&observation);
    assert(pose.from == frame && pose.to == frame && pose.mix == 0);
}

int main(void)
{
    app_observation_snapshot_t asteroid = {
        .encounter = APP_OBSERVATION_ENCOUNTER_ASTEROID, .total_elapsed_ms = 7997,
    };
    const discovery_pose_t last = discovery_animation_pose(&asteroid);
    assert(last.from == 5 && last.to == 0 && last.mix > 0.99f);
    asteroid.phase = APP_OBSERVATION_PHASE_RETURN;
    ++asteroid.total_elapsed_ms;
    const discovery_pose_t first = discovery_animation_pose(&asteroid);
    assert(first.from == 0 && first.to == 1 && first.mix == 0);

    const app_observation_encounter_t santa = APP_OBSERVATION_ENCOUNTER_SANTA;
    check_frame(santa, APP_OBSERVATION_PHASE_OBSERVE, 800, 1);
    check_frame(santa, APP_OBSERVATION_PHASE_REVEAL, 0, 2);
    check_frame(santa, APP_OBSERVATION_PHASE_REVEAL, 600, 3);
    check_frame(santa, APP_OBSERVATION_PHASE_REVEAL, 1400, 4);
    check_frame(santa, APP_OBSERVATION_PHASE_REVEAL, 3000, 5);
    check_frame(santa, APP_OBSERVATION_PHASE_REVEAL, 3120, 4);
    check_frame(santa, APP_OBSERVATION_PHASE_REVEAL, UINT64_MAX, 4);
    check_frame(santa, APP_OBSERVATION_PHASE_RETURN, 0, 6);
    check_frame(santa, APP_OBSERVATION_PHASE_RETURN, 270, 7);

    const app_observation_encounter_t cat = APP_OBSERVATION_ENCOUNTER_CAT_BOX;
    check_frame(cat, APP_OBSERVATION_PHASE_OBSERVE, 6000, 0);
    check_frame(cat, APP_OBSERVATION_PHASE_REVEAL, 0, 1);
    check_frame(cat, APP_OBSERVATION_PHASE_REVEAL, 600, 2);
    check_frame(cat, APP_OBSERVATION_PHASE_REVEAL, 1400, 3);
    check_frame(cat, APP_OBSERVATION_PHASE_REVEAL, 2400, 4);
    check_frame(cat, APP_OBSERVATION_PHASE_REVEAL, 2533, 3);
    check_frame(cat, APP_OBSERVATION_PHASE_REVEAL, 2800, 5);
    check_frame(cat, APP_OBSERVATION_PHASE_REVEAL, 3400, 6);
    check_frame(cat, APP_OBSERVATION_PHASE_REVEAL, 4000, 7);
    check_frame(cat, APP_OBSERVATION_PHASE_REVEAL, UINT64_MAX, 7);
    check_frame(cat, APP_OBSERVATION_PHASE_RETURN, 0, 7);

    const app_observation_encounter_t astronaut = APP_OBSERVATION_ENCOUNTER_ASTRONAUT_FISHING;
    check_frame(astronaut, APP_OBSERVATION_PHASE_OBSERVE, 6000, 0);
    check_frame(astronaut, APP_OBSERVATION_PHASE_REVEAL, 0, 1);
    check_frame(astronaut, APP_OBSERVATION_PHASE_REVEAL, 700, 2);
    check_frame(astronaut, APP_OBSERVATION_PHASE_REVEAL, 1500, 3);
    check_frame(astronaut, APP_OBSERVATION_PHASE_REVEAL, 2800, 4);
    check_frame(astronaut, APP_OBSERVATION_PHASE_REVEAL, 4100, 5);
    check_frame(astronaut, APP_OBSERVATION_PHASE_REVEAL, UINT64_MAX, 5);
    check_frame(astronaut, APP_OBSERVATION_PHASE_RETURN, 0, 5);

    puts("PASS: four discovery timelines, frame boundaries and return poses");
    return 0;
}
