// SPDX-License-Identifier: Apache-2.0
#include "discovery_animation.h"

static unsigned frame_at(uint64_t ms)
{
    return (unsigned)(ms * 24 / 1000);
}

unsigned discovery_frame(const app_observation_snapshot_t *s)
{
    const bool reveal = s->phase == APP_OBSERVATION_PHASE_REVEAL;
    const bool returning = s->phase == APP_OBSERVATION_PHASE_RETURN;
    const uint64_t ms = s->phase_elapsed_ms;
    unsigned first = 12;
    switch (s->encounter) {
    case APP_OBSERVATION_ENCOUNTER_SANTA:
        if (returning) {
            const unsigned wave = frame_at(ms % 1500);
            return ms < 500 ? 160 + wave : 172 + frame_at((ms - 500) % 1500);
        }
        if (reveal) {
            const uint64_t elapsed = s->gift_ms + (ms < 6750 ? ms : 6750);
            return elapsed >= 6667 ? 159 : frame_at(elapsed);
        }
        return s->gift_ms >= APP_OBSERVATION_GIFT_MS ? 41 : frame_at(s->gift_ms);
    case APP_OBSERVATION_ENCOUNTER_ASTRONAUT_FISHING:
        first = 0;
        break;
    case APP_OBSERVATION_ENCOUNTER_CAT_BOX:
    case APP_OBSERVATION_ENCOUNTER_SNAIL_ASTEROID:
    case APP_OBSERVATION_ENCOUNTER_MOON_COOKIE:
        break;
    default:
        return frame_at(s->total_elapsed_ms % 8000);
    }
    if (!reveal) {
        return returning ? 191 : 0;
    }
    const unsigned frame = first + frame_at(ms < 8000 ? ms : 8000);
    return frame < 192 ? frame : 191;
}
