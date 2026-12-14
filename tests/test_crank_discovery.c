// SPDX-License-Identifier: Apache-2.0
#include "crank_discovery.h"

#include <assert.h>
#include <stdio.h>

static mosaico_module_mgr_info_t slots[MOSAICO_MODULE_MGR_SLOT_COUNT];
static unsigned opens;
static esp_err_t auto_result;
static mosaico_module_mgr_slot_t expected_slot;

esp_err_t mosaico_module_mgr_get_info(mosaico_module_mgr_slot_t slot, mosaico_module_mgr_info_t *out)
{
    assert(slot < MOSAICO_MODULE_MGR_SLOT_COUNT);
    *out = slots[slot];
    return ESP_OK;
}

esp_err_t mosaico_drive_gen_open(const mosaico_drive_gen_config_t *config, mosaico_drive_gen_handle_t *out)
{
    assert(config->pwm_freq_hz == 8000 && config->adc_oversample == 2);
    ++opens;
    if (opens == 1) {
        assert(config->slot == MOSAICO_MODULE_MGR_SLOT_AUTO && !config->allow_invalid_descriptor);
        *out = NULL;
        return auto_result;
    }
    assert(opens == 2 && config->allow_invalid_descriptor);
    assert(config->slot == expected_slot && expected_slot != MOSAICO_MODULE_MGR_SLOT_AUTO);
    return ESP_OK;
}

static void check(esp_err_t first, mosaico_module_mgr_slot_t fallback)
{
    opens = 0;
    auto_result = first;
    expected_slot = fallback;
    mosaico_drive_gen_handle_t drive = NULL;
    const bool retry = fallback != MOSAICO_MODULE_MGR_SLOT_AUTO;
    assert(crank_open(&drive) == (retry ? ESP_OK : first));
    assert(opens == (retry ? 2U : 1U));
}

int main(void)
{
    const mosaico_module_mgr_slot_t none = MOSAICO_MODULE_MGR_SLOT_AUTO;
    const mosaico_module_mgr_slot_t left = MOSAICO_MODULE_MGR_SLOT_LEFT;
    const mosaico_module_mgr_slot_t right = MOSAICO_MODULE_MGR_SLOT_RIGHT;
    for (unsigned i = 0; i < MOSAICO_MODULE_MGR_SLOT_COUNT; ++i) {
        slots[i].slot = (mosaico_module_mgr_slot_t)i;
        slots[i].presence = MOSAICO_MODULE_PRESENCE_ABSENT;
    }
    check(ESP_ERR_TIMEOUT, none);
    for (unsigned i = 0; i < MOSAICO_MODULE_MGR_SLOT_COUNT; ++i) {
        mosaico_module_mgr_info_t *candidate = &slots[i];
        mosaico_module_mgr_info_t *other = &slots[i == left ? right : left];
        candidate->presence = MOSAICO_MODULE_PRESENCE_PRESENT;
        candidate->descriptor_state = MOSAICO_MODULE_DESCRIPTOR_INVALID;
        candidate->last_error = ESP_ERR_INVALID_RESPONSE;
        check(ESP_ERR_TIMEOUT, candidate->slot);
        check(ESP_ERR_NOT_FOUND, candidate->slot);
        check(ESP_ERR_NO_MEM, none);
        other->presence = MOSAICO_MODULE_PRESENCE_UNKNOWN;
        check(ESP_ERR_TIMEOUT, none);
        other->presence = MOSAICO_MODULE_PRESENCE_PRESENT;
        other->descriptor_state = MOSAICO_MODULE_DESCRIPTOR_INVALID;
        other->last_error = ESP_ERR_INVALID_RESPONSE;
        check(ESP_ERR_TIMEOUT, none);
        other->presence = MOSAICO_MODULE_PRESENCE_ABSENT;
        candidate->owner_state = MOSAICO_MODULE_OWNER_CLAIMED;
        check(ESP_ERR_TIMEOUT, none);
        candidate->owner_state = MOSAICO_MODULE_OWNER_FREE;
        candidate->last_error = ESP_ERR_INVALID_CRC;
        check(ESP_ERR_TIMEOUT, none);
        candidate->descriptor_state = MOSAICO_MODULE_DESCRIPTOR_VALID;
        candidate->last_error = ESP_OK;
        candidate->eeprom.board_type = MOSAICO_BOARD_TYPE_SENSOR;
        check(ESP_ERR_TIMEOUT, none);
        candidate->eeprom.board_type = MOSAICO_BOARD_TYPE_DRIVE_GEN;
        check(ESP_OK, none);
        candidate->presence = MOSAICO_MODULE_PRESENCE_ABSENT;
    }
    puts("PASS: automatic discovery, left/right prototypes and ambiguous or occupied slots");
    return 0;
}
