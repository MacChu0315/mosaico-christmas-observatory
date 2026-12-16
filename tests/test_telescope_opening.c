// SPDX-License-Identifier: Apache-2.0
#include "app_telescope.h"
#include "album.h"
#include "opening.h"
#include "discovery_data.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

enum { RED = 0xf800, GREEN = 0x07e0, BLUE = 0x001f, STAR = 0x03ff };

const discovery_data_t discovery_data[APP_OBSERVATION_ENCOUNTER_COUNT] = {
    [APP_OBSERVATION_ENCOUNTER_ASTEROID] = { .name = "asteroid" },
};

esp_gsp_err_t esp_gsp_canvas_try_push_dirty(esp_gsp_handle_t gsp, uint16_t bind, const void *pixels,
                                            size_t stride, gsp_rect_t area, esp_gsp_canvas_release_cb_t release,
                                            void *ctx)
{
    (void)area;
    assert(0 && "opening must repaint the whole display");
    return esp_gsp_canvas_try_push(gsp, bind, pixels, stride, release, ctx);
}

const uint16_t telescope_opening_cards[3][TELESCOPE_WIDTH * TELESCOPE_HEIGHT] = {
    { RED }, { GREEN }, { BLUE },
};

static struct {
    uint64_t now;
    int64_t count;
    unsigned samples;
    unsigned commands;
    uint16_t first_pixel;
    uint16_t saved;
    unsigned saves;
    unsigned phases;
    bool enabled;
    bool press;
    bool available;
    esp_gsp_timer_cb_t tick;
    void *tick_ctx;
} fake;

struct album_art {
    int reserved;
};

album_art_t *album_create(void)
{
    return calloc(1, sizeof(album_art_t));
}

void album_draw(const album_art_t *art, uint16_t seen, uint16_t *screen)
{
    assert(art);
    screen[0] = seen;
}

static void enable(void *ctx, bool enabled)
{
    (void)ctx;
    fake.enabled = enabled;
}

static bool take_press(void *ctx)
{
    (void)ctx;
    bool pressed = fake.press;
    fake.press = false;
    return pressed;
}

static void save(void *ctx, uint16_t seen)
{
    (void)ctx;
    fake.saved = seen;
    ++fake.saves;
}

struct sky_renderer {
    int reserved;
};

sky_renderer_t *sky_renderer_create(void)
{
    static sky_renderer_t renderer;
    return &renderer;
}

void sky_renderer_destroy(sky_renderer_t *renderer)
{
    (void)renderer;
}

void sky_renderer_frame(sky_renderer_t *renderer, const app_observation_snapshot_t *snapshot,
                        uint16_t *pixels)
{
    (void)renderer;
    (void)snapshot;
    pixels[0] = STAR;
    for (unsigned i = 1; i < TELESCOPE_WIDTH * TELESCOPE_HEIGHT; ++i) {
        pixels[i] = 0;
    }
}

void *esp_gsp_timer_create(esp_gsp_handle_t gsp, uint32_t period_ms, esp_gsp_timer_cb_t cb,
                           void *user_ctx)
{
    (void)gsp;
    assert(period_ms == 33);
    fake.tick = cb;
    fake.tick_ctx = user_ctx;
    return &fake;
}

esp_gsp_err_t esp_gsp_timer_delete(esp_gsp_handle_t gsp, void *timer)
{
    (void)gsp;
    assert(timer == &fake);
    return ESP_GSP_OK;
}

esp_gsp_err_t esp_gsp_canvas_try_push(esp_gsp_handle_t gsp, uint16_t bind, const void *pixels,
                                      size_t stride_bytes, esp_gsp_canvas_release_cb_t on_release,
                                      void *release_ctx)
{
    (void)gsp;
    (void)bind;
    assert(stride_bytes == TELESCOPE_WIDTH * sizeof(uint16_t));
    fake.first_pixel = ((const uint16_t *)pixels)[0];
    on_release(release_ctx);
    return ESP_GSP_OK;
}

esp_gsp_err_t esp_gsp_canvas_stop(esp_gsp_handle_t gsp, uint16_t bind)
{
    (void)gsp;
    (void)bind;
    return ESP_GSP_OK;
}

esp_gsp_err_t esp_gsp_flush(esp_gsp_handle_t gsp, uint32_t timeout_ms)
{
    (void)gsp;
    (void)timeout_ms;
    return ESP_GSP_OK;
}

static void phase(void *ctx, const app_observation_snapshot_t *state)
{
    (void)ctx;
    assert(state->round_index == 0);
    assert(state->phase == (fake.phases ? APP_OBSERVATION_PHASE_REVEAL : APP_OBSERVATION_PHASE_OBSERVE));
    ++fake.phases;
}

static bool sample(void *ctx, int64_t *count, bool *allowed)
{
    (void)ctx;
    ++fake.samples;
    *count = fake.count;
    *allowed = true;
    return fake.available;
}

static void command(void *ctx, bool active, int64_t target)
{
    (void)ctx;
    (void)target;
    assert(!active);
    ++fake.commands;
}

static uint64_t clock_ms(void *ctx)
{
    (void)ctx;
    return fake.now;
}

static app_observation_snapshot_t advance(esp_gsp_handle_t ui, app_telescope_handle_t telescope,
                                          uint64_t now)
{
    fake.now = now;
    fake.tick(ui, fake.tick_ctx);
    app_telescope_snapshot_t snapshot;
    assert(app_telescope_read(telescope, &snapshot) == ESP_GSP_OK);
    assert(snapshot.last_error == ESP_GSP_OK);
    return snapshot.observation;
}

int main(void)
{
    const app_telescope_platform_t platform = {
        .sample_encoder = sample, .command_return = command, .clock_ms = clock_ms,
        .set_input_enabled = enable, .take_album_press = take_press,
        .initial_seen = 2, .save_seen = save, .phase_changed = phase,
    };
    esp_gsp_handle_t ui = (esp_gsp_handle_t)&fake;
    app_telescope_handle_t telescope = NULL;
    fake.available = true;
    fake.count = 30;
    fake.now = 100;
    assert(app_telescope_create(ui, &platform, &telescope) == ESP_GSP_OK);

    advance(ui, telescope, 133);
    assert(fake.first_pixel == RED);
    fake.count = 3200;
    advance(ui, telescope, 133 + 2150);
    assert(fake.first_pixel == ((15 << 11) | (31 << 5)));
    advance(ui, telescope, 133 + 2300);
    assert(fake.first_pixel == GREEN);
    advance(ui, telescope, 133 + 4200);
    assert(fake.first_pixel == BLUE);
    advance(ui, telescope, 133 + 6300);
    assert(fake.first_pixel == STAR && fake.samples == 1);

    fake.available = false;
    app_observation_snapshot_t observation = advance(ui, telescope, 133 + 7500);
    assert(observation.phase == APP_OBSERVATION_PHASE_OBSERVE);
    assert(observation.total_elapsed_ms == 0 && observation.zoom_counts == 0);
    assert(observation.last_encoder_count == 30 && fake.first_pixel == STAR && fake.samples == 2);
    assert(!fake.enabled);

    fake.available = true;
    fake.count = 5000;
    observation = advance(ui, telescope, 133 + 8500);
    assert(observation.total_elapsed_ms == 0 && observation.zoom_counts == 0);
    assert(observation.last_encoder_count == 5000 && fake.first_pixel == STAR);
    assert(fake.enabled);

    fake.count += 70;
    observation = advance(ui, telescope, 133 + 8533);
    assert(observation.total_elapsed_ms == 33 && observation.zoom_counts == 70);
    assert(fake.commands == 8 && fake.saves == 0);
    fake.press = true;
    advance(ui, telescope, 9000);
    assert(!fake.enabled && fake.first_pixel == 2);
    fake.count += 3000;
    advance(ui, telescope, 15000);
    fake.press = true;
    observation = advance(ui, telescope, 16000);
    assert(fake.enabled && fake.first_pixel == STAR);
    assert(observation.total_elapsed_ms == 33 && observation.zoom_counts == 70 && fake.saves == 0);
    fake.count += 2450;
    observation = advance(ui, telescope, 16033);
    assert(observation.phase == APP_OBSERVATION_PHASE_REVEAL && fake.saved == 3 && fake.saves == 1);
    fake.press = true;
    advance(ui, telescope, 16066);
    assert(!fake.enabled && fake.first_pixel == 3);
    fake.press = true;
    observation = advance(ui, telescope, 26066);
    assert(fake.enabled && observation.phase_elapsed_ms == 0 && fake.first_pixel == STAR);
    assert(fake.phases == 2);
    assert(fake.saves == 1 && app_telescope_destroy(&telescope) == ESP_GSP_OK && !fake.enabled);
    puts("PASS: opening, fresh baseline, album pause, restore and unlock at peak");
    return 0;
}
