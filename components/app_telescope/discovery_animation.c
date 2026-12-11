// SPDX-License-Identifier: Apache-2.0
#include "discovery_animation.h"

#include <stddef.h>

typedef struct {
    unsigned frame;
    uint32_t duration_ms;
} pose_hold_t;

static const pose_hold_t santa_reveal[] = {
    {2, 600}, {3, 800}, {4, 1600}, {5, 120}, {4, 1880},
};
static const pose_hold_t cat_box_reveal[] = {
    {1, 600}, {2, 800}, {3, 1000}, {4, 133}, {3, 267}, {5, 600}, {6, 600}, {7, 1000},
};
static const pose_hold_t astronaut_reveal[] = {
    {1, 700}, {2, 800}, {3, 1300}, {4, 1300}, {5, 900},
};

static discovery_pose_t still(unsigned frame)
{
    return (discovery_pose_t) {
        .from = frame, .to = frame
    };
}

static discovery_pose_t sequence(const pose_hold_t *poses, size_t count, uint64_t elapsed_ms)
{
    for (size_t i = 0; i < count; ++i) {
        if (elapsed_ms < poses[i].duration_ms) {
            return still(poses[i].frame);
        }
        elapsed_ms -= poses[i].duration_ms;
    }
    return still(poses[count - 1].frame);
}

discovery_pose_t discovery_animation_pose(const app_observation_snapshot_t *observation)
{
    const uint64_t elapsed = observation->phase_elapsed_ms;
    const bool reveal = observation->phase == APP_OBSERVATION_PHASE_REVEAL;
    const bool returning = observation->phase == APP_OBSERVATION_PHASE_RETURN;

    switch (observation->encounter) {
    case APP_OBSERVATION_ENCOUNTER_ASTEROID: {
        const unsigned pose_ms = 1333;
        const unsigned count = 6;
        const uint64_t time = observation->total_elapsed_ms;
        const unsigned frame = (unsigned)((time / pose_ms) % count);
        const float step = (float)(time % pose_ms) / pose_ms;
        return (discovery_pose_t) {
            .from = frame, .to = (frame + 1) % count,
            .mix = step * step * (3.0f - 2.0f * step),
        };
    }
    case APP_OBSERVATION_ENCOUNTER_SANTA:
        if (returning) {
            return still(6 + (unsigned)((elapsed / 270) % 2));
        }
        if (reveal) {
            return sequence(santa_reveal, sizeof(santa_reveal) / sizeof(santa_reveal[0]), elapsed);
        }
        return still((unsigned)((elapsed / 800) % 2));
    case APP_OBSERVATION_ENCOUNTER_CAT_BOX:
        if (reveal) {
            return sequence(cat_box_reveal, sizeof(cat_box_reveal) / sizeof(cat_box_reveal[0]), elapsed);
        }
        return still(returning ? 7 : 0);
    case APP_OBSERVATION_ENCOUNTER_ASTRONAUT_FISHING:
        if (reveal) {
            return sequence(astronaut_reveal, sizeof(astronaut_reveal) / sizeof(astronaut_reveal[0]), elapsed);
        }
        return still(returning ? 5 : 0);
    default:
        return still(0);
    }
}
