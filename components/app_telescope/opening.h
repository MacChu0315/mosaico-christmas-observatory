// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "sky_renderer.h"

enum { OPENING_DURATION_MS = 7500 };
#ifdef ESP_PLATFORM
bool opening_prepare(void);
#endif

void opening_render(uint32_t elapsed_ms, sky_renderer_t *renderer,
                    const app_observation_snapshot_t *snapshot, uint16_t *pixels);
