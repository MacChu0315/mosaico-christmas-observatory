// SPDX-License-Identifier: Apache-2.0
#include "opening.h"

#include <string.h>

enum {
    FRAME_PIXELS = TELESCOPE_WIDTH * TELESCOPE_HEIGHT,
    CARD_COUNT = 3,
    FADE_MS = 300,
    WEIGHT_FULL = 256,
};

#ifdef ESP_PLATFORM
#include <zlib.h>
#include <stdlib.h>

extern const uint8_t opening_z[];
extern const unsigned opening_z_size;
static uint16_t (*telescope_opening_cards)[FRAME_PIXELS];

bool opening_prepare(void)
{
    if (telescope_opening_cards) {
        return true;
    }
    const size_t bytes = CARD_COUNT * sizeof(*telescope_opening_cards);
    uint16_t *cards = malloc(bytes);
    uLongf size = bytes;
    if (!cards || uncompress((Bytef *)cards, &size, opening_z, opening_z_size) != Z_OK || size != bytes) {
        free(cards);
        return false;
    }
    telescope_opening_cards = (uint16_t (*)[FRAME_PIXELS])cards;
    return true;
}
#else
extern const uint16_t telescope_opening_cards[CARD_COUNT][FRAME_PIXELS];
#endif

static void fade_rgb565(const uint16_t *from, const uint16_t *to, uint16_t *pixels,
                        unsigned weight)
{
    const unsigned inverse = WEIGHT_FULL - weight;
    for (unsigned i = 0; i < FRAME_PIXELS; ++i) {
        const unsigned start = from[i];
        const unsigned end = to[i];
        const unsigned r = ((start >> 11) * inverse + (end >> 11) * weight) / WEIGHT_FULL;
        const unsigned g = (((start >> 5) & 63) * inverse + ((end >> 5) & 63) * weight) / WEIGHT_FULL;
        const unsigned b = ((start & 31) * inverse + (end & 31) * weight) / WEIGHT_FULL;
        pixels[i] = (uint16_t)((r << 11) | (g << 5) | b);
    }
}

void opening_render(uint32_t elapsed_ms, sky_renderer_t *renderer,
                    const app_observation_snapshot_t *snapshot, uint16_t *pixels)
{
    static const uint32_t hold_end_ms[CARD_COUNT] = { 2000, 3900, 6000 };
    for (unsigned card = 0; card < CARD_COUNT; ++card) {
        const uint16_t *current = telescope_opening_cards[card];
        const uint32_t fade_start = hold_end_ms[card];
        if (elapsed_ms <= fade_start) {
            memcpy(pixels, current, sizeof(telescope_opening_cards[card]));
            return;
        }
        if (elapsed_ms < fade_start + FADE_MS) {
            const unsigned weight = (elapsed_ms - fade_start) * WEIGHT_FULL / FADE_MS;
            if (card + 1 == CARD_COUNT) {
                /* Render the native telescope view directly into the frame being blended. */
                sky_renderer_frame(renderer, snapshot, pixels);
                fade_rgb565(current, pixels, pixels, weight);
            } else {
                fade_rgb565(current, telescope_opening_cards[card + 1], pixels, weight);
            }
            return;
        }
    }
    sky_renderer_frame(renderer, snapshot, pixels);
}
