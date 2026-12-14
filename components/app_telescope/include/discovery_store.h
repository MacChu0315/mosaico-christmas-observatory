// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "app_observation.h"
#include "esp_err.h"

/** Device singleton. Start once at boot, before the first render callback. */
esp_err_t discovery_store_start(void);

/** Nonblocking. A non-NULL pack is borrowed until discovery_store_release(). */
const uint8_t *discovery_store_acquire(app_observation_encounter_t id);
void discovery_store_release(void);
