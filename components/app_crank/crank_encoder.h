// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdint.h>

typedef struct {
    int64_t count;
    int64_t last_raw;
    int direction;
} crank_encoder_t;

static inline void crank_encoder_attach(crank_encoder_t *encoder, int64_t raw)
{
    encoder->last_raw = raw;
}

static inline int64_t crank_encoder_update(crank_encoder_t *encoder, int64_t raw)
{
    const int64_t delta = raw - encoder->last_raw;
    if (!encoder->direction) {
        /* Ignore a single edge of jitter before the first deliberate turn. */
        if (delta > -2 && delta < 2) {
            return encoder->count;
        }
        encoder->direction = delta > 0 ? 1 : -1;
    }
    encoder->last_raw = raw;
    encoder->count += delta * encoder->direction;
    return encoder->count;
}
