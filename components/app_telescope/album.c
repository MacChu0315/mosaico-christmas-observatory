// SPDX-License-Identifier: Apache-2.0
#include "album.h"
#include "sky_renderer.h"
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

extern const uint8_t album_z[];
extern const unsigned album_z_size;

/* Layout matches tools/compile_album.py. The base contains all silhouettes. */
struct album_art {
    uint16_t base[TELESCOPE_HEIGHT][TELESCOPE_WIDTH];
    uint16_t entries[APP_OBSERVATION_ENCOUNTER_COUNT][112][108];
    uint16_t progress[APP_OBSERVATION_ENCOUNTER_COUNT + 1][40][120];
};

static const app_observation_encounter_t order[] = {
    APP_OBSERVATION_ENCOUNTER_ASTEROID, APP_OBSERVATION_ENCOUNTER_ASTEROID_CRATERED,
    APP_OBSERVATION_ENCOUNTER_ASTEROID_SHARD, APP_OBSERVATION_ENCOUNTER_ASTEROID_SLAB,
    APP_OBSERVATION_ENCOUNTER_ASTEROID_CRACKED, APP_OBSERVATION_ENCOUNTER_ASTEROID_BINARY,
    APP_OBSERVATION_ENCOUNTER_ASTEROID_CLUSTER, APP_OBSERVATION_ENCOUNTER_SANTA,
    APP_OBSERVATION_ENCOUNTER_CAT_BOX, APP_OBSERVATION_ENCOUNTER_ASTRONAUT_FISHING,
    APP_OBSERVATION_ENCOUNTER_SNAIL_ASTEROID, APP_OBSERVATION_ENCOUNTER_MOON_COOKIE,
};

_Static_assert(sizeof(order) / sizeof(order[0]) == APP_OBSERVATION_ENCOUNTER_COUNT, "Update album layout");
_Static_assert(APP_OBSERVATION_ENCOUNTER_COUNT <= 16, "Album progress uses a 16-bit mask");

album_art_t *album_create(void)
{
    album_art_t *art = malloc(sizeof(*art));
    uLongf size = sizeof(*art);
    if (!art || uncompress((Bytef *)art, &size, album_z, album_z_size) != Z_OK || size != sizeof(*art)) {
        free(art);
        return NULL;
    }
    return art;
}

void album_draw(const album_art_t *art, uint16_t seen, uint16_t *screen)
{
    memcpy(screen, art->base, sizeof(art->base));
    unsigned count = 0;
    for (unsigned i = 0; i < APP_OBSERVATION_ENCOUNTER_COUNT; ++i) {
        if (!(seen & (1U << order[i]))) {
            continue;
        }
        ++count;
        const unsigned x = 21 + (i % 4) * 110;
        const unsigned y = 83 + (i / 4) * 114;
        for (unsigned row = 0; row < 112; ++row) {
            memcpy(screen + (y + row) * TELESCOPE_WIDTH + x, art->entries[i][row], sizeof(art->entries[i][row]));
        }
    }
    for (unsigned row = 0; row < 40; ++row) {
        memcpy(screen + (20 + row) * TELESCOPE_WIDTH + 326, art->progress[count][row], sizeof(art->progress[count][row]));
    }
}
