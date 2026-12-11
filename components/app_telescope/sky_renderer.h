// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "app_observation.h"
#define TELESCOPE_WIDTH 480
#define TELESCOPE_HEIGHT 480
typedef struct sky_renderer sky_renderer_t;
sky_renderer_t *sky_renderer_create(void);
void sky_renderer_destroy(sky_renderer_t *renderer);
void sky_renderer_frame(sky_renderer_t *renderer, const app_observation_snapshot_t *state,
                        uint16_t *pixels);
