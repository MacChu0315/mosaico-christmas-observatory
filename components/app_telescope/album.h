// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <stdint.h>

typedef struct album_art album_art_t;
album_art_t *album_create(void);
void album_draw(const album_art_t *art, uint16_t seen, uint16_t *screen);
