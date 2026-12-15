// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdbool.h>

/* Filtered BSP estimates, not calibrated capacitor measurements. This check
 * can inhibit motor drive; it cannot disconnect the external harvester. */
enum { CRANK_VBUF_LIMIT_MV = 5250 };
typedef struct {
    int latest_mv;
    int max_mv;
    bool inhibited;
} crank_supply_t;

static inline bool crank_supply_sample(crank_supply_t *state, int mv)
{
    state->latest_mv = mv;
    if (mv > state->max_mv) {
        state->max_mv = mv;
    }
    if (mv < 0 || mv >= CRANK_VBUF_LIMIT_MV) {
        state->inhibited = true;
    }
    return !state->inhibited;
}
