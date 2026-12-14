// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "app_observation.h"
#include <stddef.h>

typedef struct {
    const char *name;
    const char *digest;
    const uint8_t *data;
    size_t bytes;
    unsigned frames;
    unsigned size;
    unsigned x, y;
} discovery_data_t;

extern const discovery_data_t discovery_data[APP_OBSERVATION_ENCOUNTER_COUNT];
