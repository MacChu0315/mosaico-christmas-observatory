// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "round_trace.h"
#include "esp_err.h"

/* Once per boot, before the sampler starts. The worker never waits for storage. */
esp_err_t trace_store_start(round_trace_t *trace, uint16_t service_id);
void trace_store_submit(const trace_record_t *record);
