// SPDX-License-Identifier: Apache-2.0
#define _POSIX_C_SOURCE 200809L
#include "app_telescope.h"
#include "gsp_sim_bridge.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
/* Host-only virtual encoder/actuator; never compiled into the device. */
static struct {
    app_telescope_handle_t controller;
    double encoder;
    int64_t return_target;
    int32_t last_y;
    uint64_t last_sample_ms;
    int direction;
    bool enabled, album_press, album_key_down;
    bool held, returning;
} backend;
static uint64_t clock_ms(void *ctx)
{
    (void)ctx;
    struct timespec time;
    if (clock_gettime(CLOCK_MONOTONIC, &time) != 0) {
        return backend.last_sample_ms;
    }
    return (uint64_t)time.tv_sec * 1000 + (uint64_t)time.tv_nsec / 1000000;
}
static bool sample(void *ctx, int64_t *count, bool *allowed)
{
    (void)ctx;
    uint64_t now = clock_ms(NULL);
    double dt = backend.last_sample_ms && now >= backend.last_sample_ms ?
                (now - backend.last_sample_ms) / 1000.0 : 0;
    backend.last_sample_ms = now;
    dt = fmin(dt, 0.25);
    if (backend.returning && !backend.held) {
        double remaining = backend.encoder - backend.return_target;
        if (remaining > 0) {
            double speed = fmin(1000, 180 + remaining * 0.75);
            backend.encoder -= fmin(remaining, speed * dt);
        }
    }
    *count = (int64_t)llround(backend.encoder);
    *allowed = !backend.held;
    return true;
}
static void command_return(void *ctx, bool active, int64_t target)
{
    (void)ctx;
    backend.returning = active;
    backend.return_target = target;
}
static void set_input_enabled(void *ctx, bool enabled)
{
    (void)ctx;
    backend.enabled = enabled;
    backend.held = false;
    backend.returning = false;
}

static bool take_album_press(void *ctx)
{
    (void)ctx;
    const bool pending = backend.album_press;
    backend.album_press = false;
    return pending;
}

static void pointer(esp_gsp_handle_t ui, int32_t x, int32_t y, bool pressed, void *ctx)
{
    (void)ui;
    (void)ctx;
    /* Host-only stand-in for the physical AI key. */
    if (backend.album_key_down || (pressed && !backend.held && x >= 0 && y >= 0 && x < 60 && y < 60)) {
        if (!backend.album_key_down) {
            backend.album_press = true;
        }
        backend.album_key_down = pressed;
        return;
    }
    if (!backend.enabled) {
        return;
    }
    if (pressed && backend.held && backend.last_y != y) {
        const int delta = backend.last_y - y;
        if (!backend.direction) {
            backend.direction = delta > 0 ? 1 : -1;
        }
        backend.encoder += delta * 8.0 * backend.direction;
    }
    backend.held = pressed;
    backend.last_y = y;
}
esp_gsp_err_t gsp_bridge_app_init(esp_gsp_handle_t ui)
{
    backend.direction = 0;
    const char *seed = getenv("OBSERVATORY_SEED");
    app_telescope_platform_t platform = {
        .sample_encoder = sample, .command_return = command_return, .clock_ms = clock_ms, .ctx = NULL,
        .seed = seed ? (uint32_t)strtoul(seed, NULL, 10) : (uint32_t)clock_ms(NULL),
        .set_input_enabled = set_input_enabled,
        .take_album_press = take_album_press,
    };
    esp_gsp_err_t err = app_telescope_create(ui, &platform, &backend.controller);
    if (err != ESP_GSP_OK) {
        return err;
    }
    err = esp_gsp_set_pointer_observer(ui, pointer, NULL);
    fprintf(stderr, "observatory_host: first drag after intro sets zoom direction; "
            "tap top left for the album. Input and motor are simulated.\n");
    return err;
}
void gsp_bridge_app_deinit(esp_gsp_handle_t ui)
{
    (void)esp_gsp_set_pointer_observer(ui, NULL, NULL);
    app_telescope_snapshot_t snapshot;
    if (app_telescope_read(backend.controller, &snapshot) == ESP_GSP_OK) {
        fprintf(stderr, "observatory_host: frames=%u skipped=%u last_error=%d\n",
                snapshot.frames_sent, snapshot.frames_skipped, (int)snapshot.last_error);
    }
    esp_gsp_err_t err = ESP_GSP_OK;
    for (unsigned n = 0; n < 8 && backend.controller; ++n) {
        err = app_telescope_destroy(&backend.controller);
        if (err != ESP_GSP_OK) {
            (void)gsp_sim_bridge_poll(ui, 0);
        }
    }
    if (err != ESP_GSP_OK) {
        fprintf(stderr, "observatory_host: cleanup retained context, error=%d\n", (int)err);
    }
}
