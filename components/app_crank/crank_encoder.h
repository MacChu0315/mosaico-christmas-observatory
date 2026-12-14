// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    int64_t count;
    int64_t last_raw;
    int direction;
    bool enabled;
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

/* A sample taken while viewing the intro or the album cannot select a sign.
 * Rebase on the first enabled sample, preserving any established direction. */
static inline int64_t crank_encoder_sample(crank_encoder_t *encoder, int64_t raw, bool enabled)
{
    if (!enabled || !encoder->enabled) {
        crank_encoder_attach(encoder, raw);
        encoder->enabled = enabled;
        return encoder->count;
    }
    return crank_encoder_update(encoder, raw);
}
