// SPDX-License-Identifier: Apache-2.0
#include "discovery_decoder.h"
#include "discovery_animation.h"
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#ifdef ESP_PLATFORM
#include "discovery_store.h"
#endif

struct discovery_decoder {
    z_stream stream;
    const discovery_data_t *item;
    unsigned offsets[256];
    int last;
    uint8_t pixels[DISCOVERY_FRAME_BYTES];
    uint8_t delta[DISCOVERY_FRAME_BYTES];
};

discovery_decoder_t *discovery_decoder_create(void)
{
    discovery_decoder_t *decoder = calloc(1, sizeof(*decoder));
    if (decoder && inflateInit(&decoder->stream) != Z_OK) {
        free(decoder);
        return NULL;
    }
    return decoder;
}

void discovery_decoder_destroy(discovery_decoder_t *decoder)
{
    if (decoder) {
        inflateEnd(&decoder->stream);
        free(decoder);
    }
}

static unsigned read_u16(const uint8_t *bytes)
{
    return bytes[0] | ((unsigned)bytes[1] << 8);
}

static bool index_pack(discovery_decoder_t *decoder, const discovery_data_t *item)
{
    size_t offset = item->frames;
    unsigned records = 0;
    decoder->last = -1;
    decoder->item = NULL;
    while (offset < item->bytes) {
        if (item->bytes - offset < 4 || records >= 256) {
            return false;
        }
        unsigned length = read_u16(item->data + offset);
        if (!length || length > item->bytes - offset - 4) {
            return false;
        }
        decoder->offsets[records++] = offset;
        offset += 4 + length;
    }
    for (unsigned i = 0; i < item->frames; ++i) {
        if (item->data[i] >= records) {
            return false;
        }
    }
    decoder->item = item;
    return true;
}

/* A key is a complete RGBA tile. Deltas refer to the preceding unique tile,
 * with a full key at least every 16 records for bounded seeks. */
static bool decode_record(discovery_decoder_t *decoder, const uint8_t *data, int index)
{
    const uint8_t *record = data + decoder->offsets[index];
    bool delta = read_u16(record + 2) != 0;
    if ((delta && decoder->last != index - 1) || inflateReset(&decoder->stream) != Z_OK) {
        return false;
    }
    decoder->stream.next_in = (Bytef *)(record + 4);
    decoder->stream.avail_in = read_u16(record);
    decoder->stream.next_out = delta ? decoder->delta : decoder->pixels;
    decoder->stream.avail_out = DISCOVERY_FRAME_BYTES;
    if (inflate(&decoder->stream, Z_FINISH) != Z_STREAM_END || decoder->stream.avail_out != 0) {
        decoder->last = -1;
        return false;
    }
    if (delta) {
        for (unsigned i = 0; i < DISCOVERY_FRAME_BYTES; ++i) {
            decoder->pixels[i] += decoder->delta[i];
        }
    }
    decoder->last = index;
    return true;
}

const uint8_t *discovery_decode(discovery_decoder_t *decoder, app_observation_encounter_t id, unsigned frame)
{
    if ((unsigned)id >= APP_OBSERVATION_ENCOUNTER_COUNT) {
        return NULL;
    }
    const discovery_data_t *item = &discovery_data[id];
    if (frame >= item->frames || (decoder->item != item && !index_pack(decoder, item))) {
        return NULL;
    }
    const int target = item->data[frame];
    if (target == decoder->last) {
        return decoder->pixels;
    }
    const uint8_t *data = item->data;
#ifdef ESP_PLATFORM
    const uint8_t *cached = discovery_store_acquire(id);
    if (cached) {
        data = cached;
    }
#endif
    int start = target;
    while (start > 0 && start != decoder->last + 1 && read_u16(data + decoder->offsets[start] + 2)) {
        --start;
    }
    bool ok = true;
    for (int i = start; i <= target; ++i) {
        if (!decode_record(decoder, data, i)) {
            ok = false;
            break;
        }
    }
#ifdef ESP_PLATFORM
    if (cached) {
        discovery_store_release();
    }
#endif
    return ok ? decoder->pixels : NULL;
}
