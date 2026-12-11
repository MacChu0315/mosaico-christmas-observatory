// SPDX-License-Identifier: Apache-2.0
#include "app_observation.h"

#include <assert.h>
#include <stddef.h>
#include <stdio.h>

static app_observation_t *new_model(void)
{
    app_observation_t *model = NULL;
    assert(app_observation_create(NULL, &model) == APP_OBSERVATION_OK);
    assert(model != NULL);
    return model;
}

static app_observation_snapshot_t snapshot(app_observation_t *model)
{
    app_observation_snapshot_t state;
    assert(app_observation_get_snapshot(model, &state) == APP_OBSERVATION_OK);
    return state;
}

static void update(app_observation_t *model, int64_t count, uint32_t elapsed_ms,
                   bool allowed)
{
    assert(app_observation_update(model, count, elapsed_ms, allowed) == APP_OBSERVATION_OK);
}

static void enter_asteroid_reveal(app_observation_t *model)
{
    update(model, 0, 0, false);
    update(model, 2520, 20, false);
    assert(snapshot(model).phase == APP_OBSERVATION_PHASE_REVEAL);
}

static void test_stop_hold_and_resume(void)
{
    app_observation_t *model = new_model();
    update(model, 100000, 0, false);
    assert(snapshot(model).zoom_counts == 0);
    update(model, 100840, 16, false);
    app_observation_snapshot_t before = snapshot(model);
    assert(before.zoom_counts == 840);
    assert(before.zoom01 > 0.33f && before.zoom01 < 0.34f);

    update(model, 100840, UINT32_MAX, true);
    app_observation_snapshot_t after = snapshot(model);
    assert(after.phase == APP_OBSERVATION_PHASE_OBSERVE);
    assert(after.zoom_counts == before.zoom_counts);
    assert(after.zoom01 == before.zoom01);
    assert(!after.return_requested);
    assert(after.total_elapsed_ms == (uint64_t)UINT32_MAX + 16);

    update(model, 101680, 16, false);
    assert(snapshot(model).zoom_counts == 1680);
    update(model, 101260, 16, false);
    assert(snapshot(model).zoom_counts == 1260);
    assert(app_observation_destroy(&model) == APP_OBSERVATION_OK);
}

static void test_full_reveal_and_explicit_permission(void)
{
    app_observation_t *model = new_model();
    update(model, 0, 0, true);
    update(model, 2520, UINT32_MAX, true);
    app_observation_snapshot_t state = snapshot(model);
    assert(state.phase == APP_OBSERVATION_PHASE_REVEAL);
    assert(state.phase_elapsed_ms == 0);
    assert(!state.return_requested);

    update(model, 2520, 3499, true);
    assert(snapshot(model).phase == APP_OBSERVATION_PHASE_REVEAL);
    assert(!snapshot(model).return_requested);
    update(model, 2520, 1, false);
    state = snapshot(model);
    assert(state.phase == APP_OBSERVATION_PHASE_REVEAL);
    assert(state.return_requested);
    update(model, 2520, 600000, false);
    assert(snapshot(model).phase == APP_OBSERVATION_PHASE_REVEAL);
    assert(snapshot(model).zoom_counts == 2520);

    update(model, 2520, 0, true);
    state = snapshot(model);
    assert(state.phase == APP_OBSERVATION_PHASE_RETURN);
    assert(state.phase_elapsed_ms == 0);
    assert(state.return_requested);
    assert(app_observation_destroy(&model) == APP_OBSERVATION_OK);
}

static void test_capped_counts_and_actual_reverse_motion(void)
{
    app_observation_t *model = new_model();
    enter_asteroid_reveal(model);
    update(model, 2800, 1000, false);
    update(model, 2600, 1000, false);
    app_observation_snapshot_t state = snapshot(model);
    assert(state.zoom_counts == 2520);
    assert(state.last_encoder_count == 2600);
    assert(state.return_target_count == 80);

    update(model, 2600, 1500, true);
    assert(snapshot(model).phase == APP_OBSERVATION_PHASE_RETURN);
    update(model, 2600, 1000000, true);
    assert(snapshot(model).zoom_counts == 2520);
    update(model, 2600, 1000000, false);
    assert(snapshot(model).zoom_counts == 2520);

    update(model, 2700, 20, false);
    state = snapshot(model);
    assert(state.zoom_counts == 2520);
    assert(state.return_target_count == 180);
    update(model, 2000, 20, true);
    state = snapshot(model);
    assert(state.zoom_counts == 1820);
    assert(state.return_target_count == 180);
    update(model, 181, 20, false);
    state = snapshot(model);
    assert(state.zoom_counts == 1);
    assert(state.phase == APP_OBSERVATION_PHASE_RETURN);
    assert(state.round_index == 0);
    update(model, 181, 1000000, false);
    assert(snapshot(model).round_index == 0);

    update(model, 180, 20, false);
    state = snapshot(model);
    assert(state.phase == APP_OBSERVATION_PHASE_SETTLE);
    assert(state.zoom_counts == 0);
    assert(state.phase_elapsed_ms == 0);
    assert(state.round_index == 0);
    assert(!state.return_requested);
    assert(app_observation_destroy(&model) == APP_OBSERVATION_OK);
}

static void test_zero_and_settle_before_next_round(void)
{
    app_observation_t *model = new_model();
    enter_asteroid_reveal(model);
    update(model, 2520, 3500, true);
    update(model, 0, 900, true);
    assert(snapshot(model).phase == APP_OBSERVATION_PHASE_SETTLE);

    update(model, 1000, 699, true);
    assert(snapshot(model).round_index == 0);
    assert(snapshot(model).zoom_counts == 0);
    update(model, 2000, 1, true);
    app_observation_snapshot_t state = snapshot(model);
    assert(state.phase == APP_OBSERVATION_PHASE_OBSERVE);
    assert(state.encounter == APP_OBSERVATION_ENCOUNTER_SANTA);
    assert(state.round_index == 1);
    assert(state.zoom_counts == 0);
    assert(state.phase_elapsed_ms == 0);

    update(model, 2000, 50, true);
    assert(snapshot(model).zoom_counts == 0);
    update(model, 4520, 50, true);
    assert(snapshot(model).phase == APP_OBSERVATION_PHASE_REVEAL);
    update(model, 4520, 4999, true);
    assert(snapshot(model).phase == APP_OBSERVATION_PHASE_REVEAL);
    update(model, 4520, 1, true);
    assert(snapshot(model).phase == APP_OBSERVATION_PHASE_RETURN);
    update(model, 2000, 16, true);
    update(model, 2000, 700, false);
    state = snapshot(model);
    assert(state.round_index == 2);
    assert(state.encounter == APP_OBSERVATION_ENCOUNTER_CAT_BOX);

    const app_observation_encounter_t following[] = {
        APP_OBSERVATION_ENCOUNTER_ASTRONAUT_FISHING, APP_OBSERVATION_ENCOUNTER_ASTEROID,
    };
    for (unsigned i = 0; i < sizeof(following) / sizeof(following[0]); ++i) {
        assert(snapshot(model).phase == APP_OBSERVATION_PHASE_OBSERVE);
        update(model, 4520, 50, true);
        update(model, 4520, 4999, true);
        assert(snapshot(model).phase == APP_OBSERVATION_PHASE_REVEAL);
        assert(!snapshot(model).return_requested);
        update(model, 4520, 1, false);
        assert(snapshot(model).phase == APP_OBSERVATION_PHASE_REVEAL);
        assert(snapshot(model).return_requested);
        update(model, 4520, 0, true);
        assert(snapshot(model).phase == APP_OBSERVATION_PHASE_RETURN);
        update(model, 2000, 16, true);
        update(model, 2000, 700, false);
        assert(snapshot(model).round_index == i + 3);
        assert(snapshot(model).encounter == following[i]);
        assert(snapshot(model).zoom_counts == 0);
    }
    assert(app_observation_destroy(&model) == APP_OBSERVATION_OK);
}

static void test_signed_boundaries_and_rebinding(void)
{
    app_observation_t *model = new_model();
    const int64_t minimum_count = INT64_MIN + 2520;
    assert(app_observation_bind_encoder(model, minimum_count) == APP_OBSERVATION_OK);
    update(model, INT64_MAX, 1, false);
    app_observation_snapshot_t state = snapshot(model);
    assert(state.zoom_counts == 2520);
    assert(state.phase == APP_OBSERVATION_PHASE_REVEAL);
    assert(state.return_target_count == INT64_MAX - 2520);

    update(model, INT64_MAX, 3500, true);
    update(model, minimum_count, 1, true);
    state = snapshot(model);
    assert(state.zoom_counts == 0);
    assert(state.phase == APP_OBSERVATION_PHASE_SETTLE);
    assert(state.return_target_count == minimum_count);

    assert(app_observation_reset(model) == APP_OBSERVATION_OK);
    update(model, 0, 0, false);
    update(model, -5000, 1, false);
    assert(snapshot(model).zoom_counts == 0);
    update(model, -4900, 1, false);
    assert(snapshot(model).zoom_counts == 100);
    state = snapshot(model);
    assert(app_observation_bind_encoder(model, 700000) == APP_OBSERVATION_OK);
    assert(snapshot(model).zoom_counts == 100);
    assert(snapshot(model).total_elapsed_ms == state.total_elapsed_ms);
    update(model, 700001, 1, false);
    assert(snapshot(model).zoom_counts == 101);
    assert(app_observation_destroy(&model) == APP_OBSERVATION_OK);
}

static void test_parameter_failures_and_repeatable_lifecycle(void)
{
    app_observation_t *model = NULL;
    app_observation_config_t config;
    assert(app_observation_default_config(&config) == APP_OBSERVATION_OK);
    assert(config.counts_per_observation == 2520);
    assert(config.asteroid_reveal_ms == 3500);
    assert(config.santa_reveal_ms == 5000);
    assert(config.settle_ms == 700);
    assert(app_observation_default_config(NULL) == APP_OBSERVATION_INVALID_ARGUMENT);
    assert(app_observation_create(NULL, NULL) == APP_OBSERVATION_INVALID_ARGUMENT);
    config.counts_per_observation = 0;
    assert(app_observation_create(&config, &model) == APP_OBSERVATION_INVALID_ARGUMENT);
    assert(model == NULL);
    assert(app_observation_default_config(&config) == APP_OBSERVATION_OK);
    config.settle_ms = 0;
    assert(app_observation_create(&config, &model) == APP_OBSERVATION_INVALID_ARGUMENT);
    assert(model == NULL);

    model = new_model();
    app_observation_t *original = model;
    assert(app_observation_create(NULL, &model) == APP_OBSERVATION_INVALID_ARGUMENT);
    assert(model == original);
    update(model, 500, 10, false);
    update(model, 1000, 20, false);
    app_observation_snapshot_t before = snapshot(model);
    assert(app_observation_update(model, INT64_MIN, 999, true) == APP_OBSERVATION_COUNT_RANGE);
    assert(app_observation_bind_encoder(model, INT64_MIN) == APP_OBSERVATION_COUNT_RANGE);
    app_observation_snapshot_t after = snapshot(model);
    assert(after.zoom_counts == before.zoom_counts);
    assert(after.last_encoder_count == before.last_encoder_count);
    assert(after.total_elapsed_ms == before.total_elapsed_ms);
    assert(after.phase_elapsed_ms == before.phase_elapsed_ms);
    assert(after.phase == before.phase);
    assert(after.return_target_count == before.return_target_count);

    assert(app_observation_update(NULL, 0, 0, false) == APP_OBSERVATION_INVALID_ARGUMENT);
    assert(app_observation_bind_encoder(NULL, 0) == APP_OBSERVATION_INVALID_ARGUMENT);
    assert(app_observation_get_snapshot(NULL, &after) == APP_OBSERVATION_INVALID_ARGUMENT);
    assert(after.zoom_counts == before.zoom_counts);
    assert(app_observation_get_snapshot(model, NULL) == APP_OBSERVATION_INVALID_ARGUMENT);
    assert(app_observation_reset(NULL) == APP_OBSERVATION_INVALID_ARGUMENT);
    assert(app_observation_reset(model) == APP_OBSERVATION_OK);
    assert(app_observation_reset(model) == APP_OBSERVATION_OK);
    after = snapshot(model);
    assert(!after.encoder_bound);
    assert(after.zoom_counts == 0);
    assert(after.round_index == 0);
    assert(after.total_elapsed_ms == 0);
    update(model, -90000, 0, false);
    assert(snapshot(model).zoom_counts == 0);
    assert(app_observation_destroy(NULL) == APP_OBSERVATION_INVALID_ARGUMENT);
    assert(app_observation_destroy(&model) == APP_OBSERVATION_OK);
    assert(model == NULL);
    assert(app_observation_destroy(&model) == APP_OBSERVATION_OK);
}

static void test_custom_config_and_independent_models(void)
{
    const app_observation_config_t config = {
        .counts_per_observation = 10,
        .asteroid_reveal_ms = 20,
        .santa_reveal_ms = 30,
        .settle_ms = 40,
    };
    app_observation_t *custom = NULL;
    assert(app_observation_create(&config, &custom) == APP_OBSERVATION_OK);
    app_observation_t *other = new_model();
    update(custom, 0, 0, false);
    update(custom, 10, 1, true);
    update(custom, 10, 19, true);
    assert(snapshot(custom).phase == APP_OBSERVATION_PHASE_REVEAL);
    update(custom, 10, 1, true);
    assert(snapshot(custom).phase == APP_OBSERVATION_PHASE_RETURN);
    update(custom, 0, 1, true);
    update(custom, 0, 39, false);
    assert(snapshot(custom).phase == APP_OBSERVATION_PHASE_SETTLE);
    update(custom, 0, 1, false);
    assert(snapshot(custom).round_index == 1);
    assert(snapshot(other).round_index == 0);
    assert(snapshot(other).total_elapsed_ms == 0);
    assert(!snapshot(other).encoder_bound);
    assert(app_observation_destroy(&custom) == APP_OBSERVATION_OK);
    assert(app_observation_destroy(&other) == APP_OBSERVATION_OK);
}

int main(void)
{
    test_stop_hold_and_resume();
    test_full_reveal_and_explicit_permission();
    test_capped_counts_and_actual_reverse_motion();
    test_zero_and_settle_before_next_round();
    test_signed_boundaries_and_rebinding();
    test_parameter_failures_and_repeatable_lifecycle();
    test_custom_config_and_independent_models();
    puts("PASS: 7 observation behavior tests");
    return 0;
}
