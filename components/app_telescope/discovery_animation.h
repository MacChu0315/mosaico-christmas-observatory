// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "app_observation.h"

enum {
    DISCOVERY_FRAME_SIZE = 128,
    DISCOVERY_FRAME_BYTES = DISCOVERY_FRAME_SIZE * DISCOVERY_FRAME_SIZE * 4,
};

unsigned discovery_frame(const app_observation_snapshot_t *observation);
