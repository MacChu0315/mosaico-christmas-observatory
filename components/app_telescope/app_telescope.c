// SPDX-License-Identifier: Apache-2.0
#include "app_telescope.h"
#include "album.h"
#include "opening.h"
#include "discovery_data.h"
#ifdef ESP_PLATFORM
#include "esp_random.h"
#endif
#include "sky_renderer.h"
#define GSP_BUNDLE_ENABLE_RAW_IDS
#include "bundle_gsp.h"
#include <inttypes.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#define FRAME_MS 33U
#define FRAME_POOL_SIZE 3
#define FRAME_BYTES (TELESCOPE_WIDTH * TELESCOPE_HEIGHT * sizeof(uint16_t))
typedef struct {
    uint16_t *pixels;
    atomic_bool busy;
} frame_t;
typedef enum {
    OPENING_STARTING,
    OPENING_PLAYING,
    OPENING_COMPLETE,
} opening_state_t;
struct app_telescope {
    esp_gsp_handle_t ui;
    app_observation_t *model;
    sky_renderer_t *renderer;
    album_art_t *album;
    uint16_t seen;
    bool album_open;
    bool album_presented;
    bool rebind_input;
    app_telescope_platform_t platform;
    frame_t frames[FRAME_POOL_SIZE];
    void *timer;
    uint64_t last_ms;
    uint32_t opening_elapsed_ms;
    opening_state_t opening;
    app_observation_snapshot_t snapshot;
    esp_gsp_err_t last_error;
    unsigned frames_sent, frames_skipped;
    int last_phase;
    bool peak_submitted;
    bool closing;
};
static void frame_released(void *ctx)
{
    frame_t *f = ctx;
    atomic_store_explicit(&f->busy, false, memory_order_release);
}
static void paint(struct app_telescope *s)
{
    frame_t *f = NULL;
    for (unsigned i = 0; i < FRAME_POOL_SIZE; ++i) {
        bool expected = false;
        if (atomic_compare_exchange_strong(&s->frames[i].busy, &expected, true)) {
            f = &s->frames[i];
            break;
        }
    }
    if (!f) {
        ++s->frames_skipped;
        return;
    }
    if (s->album_open) {
        album_draw(s->album, s->seen, f->pixels);
    } else if (s->opening == OPENING_COMPLETE) {
        sky_renderer_frame(s->renderer, &s->snapshot, f->pixels);
    } else {
        opening_render(s->opening_elapsed_ms, s->renderer, &s->snapshot, f->pixels);
    }
    const bool peak = !s->album_open && s->snapshot.phase == APP_OBSERVATION_PHASE_REVEAL;
    esp_gsp_err_t err;
    if (peak && s->peak_submitted) {
        /* Shift the validated v7 envelope with the sprite for the whole reveal. */
        const int dx = s->snapshot.target_dx_px;
        const int dy = s->snapshot.target_dy_px;
        const gsp_rect_t area = { .x1 = 176 + dx, .y1 = 188 + dy, .x2 = 344 + dx, .y2 = 352 + dy };
        err = esp_gsp_canvas_try_push_dirty(s->ui, GSP_OBSERVATORY_BIND_SKY, f->pixels,
                                            TELESCOPE_WIDTH * 2, area, frame_released, f);
    } else {
        err = esp_gsp_canvas_try_push(s->ui, GSP_OBSERVATORY_BIND_SKY, f->pixels,
                                      TELESCOPE_WIDTH * 2, frame_released, f);
    }
    if (err != ESP_GSP_OK) {
        atomic_store(&f->busy, false);
        if (err == ESP_GSP_ERR_TIMEOUT) {
            ++s->frames_skipped;
        } else {
            s->last_error = err;
        }
    } else {
        s->peak_submitted = peak;
        s->album_presented = s->album_open;
        ++s->frames_sent;
    }
}

static bool enable_input(struct app_telescope *s)
{
    int64_t count = s->snapshot.last_encoder_count;
    bool allowed = false;
    if (s->platform.sample_encoder && !s->platform.sample_encoder(s->platform.ctx, &count, &allowed)) {
        return false;
    }
    if (app_observation_bind_encoder(s->model, count) != APP_OBSERVATION_OK) {
        s->last_error = ESP_GSP_ERR_INVALID_ARG;
        return false;
    }
    (void)app_observation_get_snapshot(s->model, &s->snapshot);
    if (s->platform.set_input_enabled) {
        s->platform.set_input_enabled(s->platform.ctx, true);
    }
    return true;
}

static void tick_opening(struct app_telescope *s, uint64_t elapsed)
{
    if (s->opening == OPENING_STARTING) {
        s->opening = OPENING_PLAYING;
    } else {
        const uint32_t remaining = OPENING_DURATION_MS - s->opening_elapsed_ms;
        s->opening_elapsed_ms += elapsed < remaining ? (uint32_t)elapsed : remaining;
    }
    if (s->platform.command_return) {
        s->platform.command_return(s->platform.ctx, false, s->snapshot.return_target_count);
    }

    if (s->opening_elapsed_ms == OPENING_DURATION_MS && enable_input(s)) {
        s->opening = OPENING_COMPLETE;
    }
    paint(s);
}

static void tick(esp_gsp_handle_t ui, void *ctx)
{
    (void)ui;
    struct app_telescope *s = ctx;
    if (s->closing) {
        return;
    }
    uint64_t now = s->platform.clock_ms ? s->platform.clock_ms(s->platform.ctx) : s->last_ms + FRAME_MS;
    uint64_t elapsed = now >= s->last_ms ? now - s->last_ms : 0;
    s->last_ms = now;
    if (s->platform.take_album_press && s->platform.take_album_press(s->platform.ctx)) {
        s->album_open = !s->album_open;
        s->album_presented = false;
        s->peak_submitted = false;
        elapsed = 0;
        if (s->album_open) {
            if (s->platform.set_input_enabled) {
                s->platform.set_input_enabled(s->platform.ctx, false);
            }
            if (s->platform.command_return) {
                s->platform.command_return(s->platform.ctx, false, s->snapshot.return_target_count);
            }
        } else {
            s->rebind_input = s->opening == OPENING_COMPLETE;
        }
        fprintf(stderr, "observatory: album=%s seen=0x%03x\n", s->album_open ? "open" : "closed", s->seen);
    }
    if (s->album_open) {
        if (!s->album_presented) {
            paint(s);
        }
        return;
    }
    if (s->rebind_input) {
        s->rebind_input = !enable_input(s);
        paint(s);
        return;
    }
    if (s->opening != OPENING_COMPLETE) {
        tick_opening(s, elapsed);
        return;
    }
    uint32_t dt = (uint32_t)(elapsed > 250 ? 250 : elapsed);
    int64_t count = s->snapshot.last_encoder_count;
    bool allowed = false;
    bool sampled = !s->platform.sample_encoder ||
                   s->platform.sample_encoder(s->platform.ctx, &count, &allowed);
    if (!sampled) {
        allowed = false;
        count = s->snapshot.last_encoder_count;
    }
    if (app_observation_update(s->model, count, dt, allowed) != APP_OBSERVATION_OK) {
        s->last_error = ESP_GSP_ERR_INVALID_ARG;
        if (s->platform.command_return) {
            s->platform.command_return(s->platform.ctx, false, count);
        }
        return;
    }
    const bool was_revealing = s->snapshot.phase == APP_OBSERVATION_PHASE_REVEAL;
    (void)app_observation_get_snapshot(s->model, &s->snapshot);
    if (!was_revealing && s->snapshot.phase == APP_OBSERVATION_PHASE_REVEAL) {
        const uint16_t bit = 1U << s->snapshot.encounter;
        if (!(s->seen & bit)) {
            s->seen |= bit;
            if (s->platform.save_seen) {
                s->platform.save_seen(s->platform.ctx, s->seen);
            }
        }
    }
    if (!was_revealing || s->snapshot.phase != APP_OBSERVATION_PHASE_REVEAL) {
        s->peak_submitted = false;
    }
    if (s->last_phase != (int)s->snapshot.phase && s->platform.phase_changed) {
        s->platform.phase_changed(s->platform.ctx, &s->snapshot);
    }
    if (s->platform.command_return) {
        bool active = sampled && allowed && s->snapshot.phase == APP_OBSERVATION_PHASE_RETURN;
        s->platform.command_return(s->platform.ctx, active, s->snapshot.return_target_count);
    }
    if (s->last_phase != (int)s->snapshot.phase) {
        s->last_phase = (int)s->snapshot.phase;
        fprintf(stderr, "observatory: round=%" PRIu32 " encounter=%s phase=%d zoom=%.3f count=%" PRId64 "\n",
                s->snapshot.round_index,
                discovery_data[s->snapshot.encounter].name,
                s->last_phase, s->snapshot.zoom01, s->snapshot.last_encoder_count);
    }
    paint(s);
}
static void free_state(struct app_telescope *s)
{
    for (unsigned i = 0; i < FRAME_POOL_SIZE; ++i) {
        free(s->frames[i].pixels);
    }
    sky_renderer_destroy(s->renderer);
    free(s->album);
    (void)app_observation_destroy(&s->model);
    free(s);
}
esp_gsp_err_t app_telescope_create(esp_gsp_handle_t ui, const app_telescope_platform_t *platform,
                                   app_telescope_handle_t *out)
{
    if (!ui || !out || *out) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    struct app_telescope *s = calloc(1, sizeof(*s));
    if (!s) {
        return ESP_GSP_ERR_NO_MEM;
    }
    s->ui = ui;
    s->last_phase = -1;
    if (platform) {
        s->platform = *platform;
        s->seen = platform->initial_seen;
    }
    app_observation_config_t config;
    (void)app_observation_default_config(&config);
#ifdef ESP_PLATFORM
    config.seed = esp_random();
    if (!opening_prepare()) {
        free(s);
        return ESP_GSP_ERR_NO_MEM;
    }
#else
    config.seed = s->platform.seed;
#endif
    if (app_observation_create(&config, &s->model) != APP_OBSERVATION_OK) {
        free(s);
        return ESP_GSP_ERR_NO_MEM;
    }
    s->renderer = sky_renderer_create();
    if (s->platform.take_album_press) {
        s->album = album_create();
        if (!s->album) {
            free_state(s);
            return ESP_GSP_ERR_NO_MEM;
        }
    }
    for (unsigned i = 0; i < FRAME_POOL_SIZE; ++i) {
        atomic_init(&s->frames[i].busy, false);
        s->frames[i].pixels = malloc(FRAME_BYTES);
        if (!s->frames[i].pixels) {
            free_state(s);
            return ESP_GSP_ERR_NO_MEM;
        }
    }
    if (!s->renderer) {
        free_state(s);
        return ESP_GSP_ERR_NO_MEM;
    }
    int64_t count = 0;
    bool allowed = false;
    if (s->platform.sample_encoder &&
            !s->platform.sample_encoder(s->platform.ctx, &count, &allowed)) {
        free_state(s);
        return ESP_GSP_ERR_INVALID_STATE;
    }
    if (app_observation_bind_encoder(s->model, count) != APP_OBSERVATION_OK) {
        free_state(s);
        return ESP_GSP_ERR_INVALID_ARG;
    }
    (void)app_observation_get_snapshot(s->model, &s->snapshot);
    s->last_ms = s->platform.clock_ms ? s->platform.clock_ms(s->platform.ctx) : 0;
    s->timer = esp_gsp_timer_create(ui, FRAME_MS, tick, s);
    if (!s->timer) {
        free_state(s);
        return ESP_GSP_ERR_NO_MEM;
    }
    *out = s;
    return ESP_GSP_OK;
}
esp_gsp_err_t app_telescope_read(app_telescope_handle_t s, app_telescope_snapshot_t *out)
{
    if (!s || !out) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    *out = (app_telescope_snapshot_t) {
        .observation = s->snapshot, .last_error = s->last_error,
        .frames_sent = s->frames_sent, .frames_skipped = s->frames_skipped,
        .seen = s->seen, .album_open = s->album_open,
    };
    return ESP_GSP_OK;
}
esp_gsp_err_t app_telescope_destroy(app_telescope_handle_t *handle)
{
    if (!handle) {
        return ESP_GSP_ERR_INVALID_ARG;
    }
    struct app_telescope *s = *handle;
    if (!s) {
        return ESP_GSP_OK;
    }
    s->closing = true;
    if (s->platform.set_input_enabled) {
        s->platform.set_input_enabled(s->platform.ctx, false);
    }
    if (s->platform.command_return) {
        s->platform.command_return(s->platform.ctx, false, s->snapshot.last_encoder_count);
    }
    if (s->timer) {
        esp_gsp_err_t err = esp_gsp_timer_delete(s->ui, s->timer);
        if (err != ESP_GSP_OK) {
            return err;
        }
        s->timer = NULL;
    }
    esp_gsp_err_t err = esp_gsp_canvas_stop(s->ui, GSP_OBSERVATORY_BIND_SKY);
    if (err != ESP_GSP_OK) {
        return err;
    }
    err = esp_gsp_flush(s->ui, 1000);
    if (err != ESP_GSP_OK) {
        return err;
    }
    for (unsigned i = 0; i < FRAME_POOL_SIZE; ++i) {
        if (atomic_load(&s->frames[i].busy)) {
            return ESP_GSP_ERR_INVALID_STATE;
        }
    }
    free_state(s);
    *handle = NULL;
    return ESP_GSP_OK;
}
