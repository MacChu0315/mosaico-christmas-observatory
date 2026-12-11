// SPDX-License-Identifier: Apache-2.0
#include "app_observation.h"
#include "crank_encoder.h"

#include <assert.h>
#include <stddef.h>
#include <stdio.h>

static void check_zoom(app_observation_t *observation, int64_t count, uint32_t zoom_counts)
{
    app_observation_snapshot_t snapshot;
    assert(app_observation_update(observation, count, 33, false) == APP_OBSERVATION_OK);
    assert(app_observation_get_snapshot(observation, &snapshot) == APP_OBSERVATION_OK);
    assert(snapshot.zoom_counts == zoom_counts);
    assert(snapshot.phase == APP_OBSERVATION_PHASE_OBSERVE);
}

static void check_direction(int direction)
{
    crank_encoder_t encoder = {0};
    app_observation_t *observation = NULL;
    assert(app_observation_create(NULL, &observation) == APP_OBSERVATION_OK);
    assert(app_observation_bind_encoder(observation, encoder.count) == APP_OBSERVATION_OK);

    crank_encoder_attach(&encoder, 100);
    check_zoom(observation, crank_encoder_update(&encoder, 100 - direction), 0);
    assert(encoder.direction == 0);
    check_zoom(observation, crank_encoder_update(&encoder, 100 + direction * 80), 80);
    check_zoom(observation, crank_encoder_update(&encoder, 100 + direction * 80), 80);
    check_zoom(observation, crank_encoder_update(&encoder, 100 + direction * 60), 60);

    /* A new BSP handle starts its raw count over. Preserve zoom and direction. */
    crank_encoder_attach(&encoder, 0);
    check_zoom(observation, crank_encoder_update(&encoder, 0), 60);
    check_zoom(observation, crank_encoder_update(&encoder, direction * 40), 100);
    assert(app_observation_destroy(&observation) == APP_OBSERVATION_OK);
}

int main(void)
{
    check_direction(1);
    check_direction(-1);
    puts("PASS: H2 encoder zoom, stop, reverse and reconnect in either starting direction");
    return 0;
}
