// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "discovery_data.h"

typedef struct discovery_decoder discovery_decoder_t;
discovery_decoder_t *discovery_decoder_create(void);
void discovery_decoder_destroy(discovery_decoder_t *decoder);
const uint8_t *discovery_decode(discovery_decoder_t *decoder, app_observation_encounter_t id, unsigned frame);
