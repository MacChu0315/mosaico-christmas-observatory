// SPDX-License-Identifier: Apache-2.0
#include "sky_renderer.h"
#include "discovery_animation.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PIXELS (TELESCOPE_WIDTH * TELESCOPE_HEIGHT)
#define STAR_COUNT 144
#define APERTURE_RADIUS 226.0f
#define PI_F 3.14159265359f

extern const uint8_t telescope_discovery_asteroid[6 * DISCOVERY_FRAME_BYTES];
extern const uint8_t telescope_discovery_santa[8 * DISCOVERY_FRAME_BYTES];
extern const uint8_t telescope_discovery_cat_box[8 * DISCOVERY_FRAME_BYTES];
extern const uint8_t telescope_discovery_astronaut_fishing[6 * DISCOVERY_FRAME_BYTES];

static const struct {
    const uint8_t *pixels;
    float max_draw_size;
} discoveries[APP_OBSERVATION_ENCOUNTER_COUNT] = {
    [APP_OBSERVATION_ENCOUNTER_ASTEROID] = { telescope_discovery_asteroid, 94.0f },
    [APP_OBSERVATION_ENCOUNTER_SANTA] = { telescope_discovery_santa, 84.0f },
    [APP_OBSERVATION_ENCOUNTER_CAT_BOX] = { telescope_discovery_cat_box, 112.0f },
    [APP_OBSERVATION_ENCOUNTER_ASTRONAUT_FISHING] = { telescope_discovery_astronaut_fishing, 112.0f },
};

typedef struct {
    float x, y, layer, brightness, phase;
} star_t;

struct sky_renderer {
    uint8_t shade[PIXELS];
    star_t stars[STAR_COUNT];
};

static uint32_t noise(uint32_t n)
{
    n ^= n >> 16;
    n *= 0x7feb352du;
    n ^= n >> 15;
    n *= 0x846ca68bu;
    return n ^ (n >> 16);
}

static float fraction(uint32_t n)
{
    return (noise(n) & 0xffffu) / 65535.0f;
}

static float smooth(float a, float b, float x)
{
    float t = fminf(1.0f, fmaxf(0.0f, (x - a) / (b - a)));
    return t * t * (3.0f - 2.0f * t);
}

static uint16_t rgb(unsigned r, unsigned g, unsigned b)
{
    return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

static void blend(uint16_t *pixels, int x, int y, unsigned r, unsigned g,
                  unsigned b, float alpha)
{
    if ((unsigned)x >= TELESCOPE_WIDTH || (unsigned)y >= TELESCOPE_HEIGHT || alpha <= 0) {
        return;
    }
    float dx = x - 240.0f, dy = y - 240.0f;
    if (dx * dx + dy * dy >= APERTURE_RADIUS * APERTURE_RADIUS) {
        return;
    }
    alpha = fminf(alpha, 1.0f);
    uint16_t old = pixels[y * TELESCOPE_WIDTH + x];
    float red = ((old >> 11) & 31) * (255.0f / 31);
    float green = ((old >> 5) & 63) * (255.0f / 63);
    float blue = (old & 31) * (255.0f / 31);
    pixels[y * TELESCOPE_WIDTH + x] = rgb((unsigned)(red + (r - red) * alpha),
                                          (unsigned)(green + (g - green) * alpha),
                                          (unsigned)(blue + (b - blue) * alpha));
}

sky_renderer_t *sky_renderer_create(void)
{
    sky_renderer_t *r = calloc(1, sizeof(*r));
    if (!r) {
        return NULL;
    }
    for (int y = 0; y < TELESCOPE_HEIGHT; ++y) {
        for (int x = 0; x < TELESCOPE_WIDTH; ++x) {
            float dx = x - 240.0f, dy = y - 240.0f;
            float radius = sqrtf(dx * dx + dy * dy);
            unsigned i = (unsigned)(y * TELESCOPE_WIDTH + x);
            if (radius < APERTURE_RADIUS) {
                float grain = (int)(noise(i + 871) & 7u) - 3.0f;
                r->shade[i] = (uint8_t)fmaxf(1.0f, 30.0f - 11.0f * radius / APERTURE_RADIUS + grain);
            }
        }
    }
    for (unsigned i = 0; i < STAR_COUNT; ++i) {
        unsigned layer = i < 16 ? 0 : (i < 44 ? 1 : (i < 86 ? 2 : 3));
        float radius = sqrtf(fraction(i * 7 + 23)) * 252.0f;
        float angle = fraction(i * 7 + 41) * 2 * PI_F;
        r->stars[i] = (star_t) {
            .x = radius * cosf(angle), .y = radius * sinf(angle),
            .layer = layer * 1.55f,
            .brightness = 0.34f + fraction(i * 7 + 9) * 0.52f,
            .phase = fraction(i * 7 + 5) * 2 * PI_F,
        };
    }
    r->stars[0].x = 64;
    r->stars[0].y = -76;
    r->stars[0].brightness = 1.0f;
    return r;
}

void sky_renderer_destroy(sky_renderer_t *r)
{
    free(r);
}

static void star_dot(uint16_t *pixels, float x, float y, float light, bool anchor)
{
    int ix = (int)lroundf(x), iy = (int)lroundf(y);
    float core = fminf(1.0f, light * 1.6f);
    blend(pixels, ix, iy, 250, 243, 223, core);
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            if (!dx && !dy) {
                continue;
            }
            float dist = (x - (ix + dx)) * (x - (ix + dx)) +
                         (y - (iy + dy)) * (y - (iy + dy));
            blend(pixels, ix + dx, iy + dy, 229, 231, 228,
                  core * expf(-dist * 0.95f) * 0.72f);
        }
    }
    if (anchor) {
        for (int d = 1; d <= 4; ++d) {
            float a = core * (5 - d) * 0.10f;
            blend(pixels, ix + d, iy, 238, 231, 207, a);
            blend(pixels, ix - d, iy, 238, 231, 207, a);
            blend(pixels, ix, iy + d, 238, 231, 207, a);
            blend(pixels, ix, iy - d, 238, 231, 207, a);
        }
    }
}

static void galaxy(uint16_t *pixels, float cx, float cy, float scale, float alpha, float rotation)
{
    if (alpha <= 0.01f || scale < 0.4f) {
        return;
    }
    int extent = (int)ceilf(19 * scale);
    float co = cosf(rotation), si = sinf(rotation);
    for (int y = -extent; y <= extent; ++y) {
        for (int x = -extent; x <= extent; ++x) {
            float u = (co * x + si * y) / (17 * scale);
            float v = (-si * x + co * y) / (6 * scale);
            float radius = sqrtf(u * u + v * v);
            if (radius > 1.1f) {
                continue;
            }
            float angle = atan2f(v, u);
            float arms = 0.5f + 0.5f * cosf(angle * 2 - radius * 9);
            float light = expf(-radius * radius * 5) * (0.10f + 0.11f * arms);
            light += expf(-(x * x + y * y) / (3 * scale * scale)) * 0.31f;
            blend(pixels, (int)cx + x, (int)cy + y, 166, 161, 148, alpha * light);
        }
    }
}

/* Sampling two immutable RGBA sprite frames also blends their premultiplied
 * colors, so transparent borders cannot leave a dark fringe during transition. */
static void sprite(uint16_t *pixels, const uint8_t *atlas, discovery_pose_t pose,
                   float cx, float cy, float draw_size, float opacity)
{
    if (draw_size < 1.5f || opacity <= 0) {
        return;
    }
    const float scale = draw_size / DISCOVERY_FRAME_SIZE;
    const int extent = (int)ceilf(draw_size / 2);
    const int x = (int)lroundf(cx);
    const int y = (int)lroundf(cy);
    const uint8_t *from = atlas + pose.from * DISCOVERY_FRAME_BYTES;
    const uint8_t *to = atlas + pose.to * DISCOVERY_FRAME_BYTES;
    for (int dy = -extent; dy <= extent; ++dy) {
        const int sy = (int)floorf(dy / scale + DISCOVERY_FRAME_SIZE / 2.0f);
        if ((unsigned)sy >= DISCOVERY_FRAME_SIZE) {
            continue;
        }
        for (int dx = -extent; dx <= extent; ++dx) {
            const int sx = (int)floorf(dx / scale + DISCOVERY_FRAME_SIZE / 2.0f);
            if ((unsigned)sx >= DISCOVERY_FRAME_SIZE) {
                continue;
            }
            const size_t p = ((size_t)sy * DISCOVERY_FRAME_SIZE + (unsigned)sx) * 4;
            const uint8_t *a = from + p;
            const uint8_t *b = to + p;
            float aa = a[3] * (1 - pose.mix), ab = b[3] * pose.mix;
            float alpha = aa + ab;
            if (alpha < 1) {
                continue;
            }
            blend(pixels, x + dx, y + dy,
                  (unsigned)((a[0] * aa + b[0] * ab) / alpha),
                  (unsigned)((a[1] * aa + b[1] * ab) / alpha),
                  (unsigned)((a[2] * aa + b[2] * ab) / alpha),
                  alpha / 255.0f * opacity);
        }
    }
}

static void target(uint16_t *pixels, const app_observation_snapshot_t *s)
{
    float travel = exp2f(s->zoom01 * 5.0f);
    float cx = 240 + 0.65f * travel;
    float cy = 240 + 0.95f * travel;
    float opacity = 0.20f + 0.80f * smooth(0.18f, 0.72f, s->zoom01);
    if (s->zoom01 < 0.16f) {
        blend(pixels, (int)cx, (int)cy, 133, 137, 133, 0.45f);
        return;
    }
    const unsigned encounter = (unsigned)s->encounter;
    if (encounter < APP_OBSERVATION_ENCOUNTER_COUNT) {
        const float size = discoveries[encounter].max_draw_size * travel / 32.0f;
        sprite(pixels, discoveries[encounter].pixels, discovery_animation_pose(s), cx, cy, size, opacity);
    }
}

void sky_renderer_frame(sky_renderer_t *r, const app_observation_snapshot_t *s,
                        uint16_t *pixels)
{
    if (!r || !s || !pixels) {
        return;
    }
    float depth = s->zoom01;
    for (unsigned i = 0; i < PIXELS; ++i) {
        unsigned v = r->shade[i];
        if (!v) {
            pixels[i] = rgb(0, 0, 0);
        } else {
            float f = 1.0f - depth * 0.57f;
            pixels[i] = rgb((unsigned)((v * 0.48f + 2) * f),
                            (unsigned)((v * 0.77f + 3) * f),
                            (unsigned)((v + 6) * f));
        }
    }
    float zoom = depth * 4.65f;
    float time = (float)(s->total_elapsed_ms % 180000) / 1000;
    for (unsigned i = 0; i < STAR_COUNT; ++i) {
        const star_t *star = &r->stars[i];
        float visibility = star->layer == 0 ? 1 : smooth(star->layer - 1.25f, star->layer - 0.1f, zoom);
        float scale = exp2f(zoom - star->layer);
        float x = 240 + star->x * scale, y = 240 + star->y * scale;
        float dx = x - 240, dy = y - 240;
        if (dx * dx + dy * dy > 226 * 226 || visibility < 0.01f) {
            continue;
        }
        float twinkle = 0.96f + 0.04f * sinf(time * 0.65f + star->phase);
        star_dot(pixels, x, y, star->brightness * visibility * twinkle,
                 i == 0 || (i == 90 && depth > 0.76f));
    }
    float galaxy_scale = exp2f((depth - 1) * 4.65f);
    float g_alpha = smooth(0.42f, 0.94f, depth);
    galaxy(pixels, 240 - 68 * galaxy_scale, 240 - 59 * galaxy_scale,
           galaxy_scale, g_alpha, -0.36f);
    galaxy(pixels, 240 + 99 * galaxy_scale, 240 + 71 * galaxy_scale,
           galaxy_scale * 1.15f, g_alpha * 0.75f, -0.55f);
    target(pixels, s);
}
