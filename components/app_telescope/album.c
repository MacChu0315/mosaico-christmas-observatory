// SPDX-License-Identifier: Apache-2.0
#include "album.h"
#include "sky_renderer.h"
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

extern const uint8_t album_z[];
extern const unsigned album_z_size;

/* Layout matches tools/compile_album.py. The base contains all silhouettes. */
enum { CELL_W = 112, CELL_H = 144 };

struct album_art {
    uint16_t base[TELESCOPE_HEIGHT][TELESCOPE_WIDTH];
    uint16_t entries[APP_OBSERVATION_ENCOUNTER_COUNT][CELL_H][CELL_W];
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
    for (unsigned i = 0; i < APP_OBSERVATION_ENCOUNTER_COUNT; ++i) {
        if (!(seen & (1U << order[i]))) {
            continue;
        }
        const unsigned x = 16 + (i % 4) * CELL_W;
        const unsigned y = 24 + (i / 4) * CELL_H;
        for (unsigned row = 0; row < CELL_H; ++row) {
            memcpy(screen + (y + row) * TELESCOPE_WIDTH + x, art->entries[i][row], sizeof(art->entries[i][row]));
        }
    }
}
