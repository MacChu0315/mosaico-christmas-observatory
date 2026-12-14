// SPDX-License-Identifier: Apache-2.0
#include "crank_discovery.h"

esp_err_t crank_open(mosaico_drive_gen_handle_t *drive)
{
    mosaico_drive_gen_config_t config = MOSAICO_DRIVE_GEN_DEFAULT_CONFIG();
    config.discovery_timeout_ms = 800;
    config.adc_oversample = 2;
    config.pwm_freq_hz = 8000;

    /* Prefer a positively identified Drive & Generate on either connector. */
    esp_err_t err = mosaico_drive_gen_open(&config, drive);
    if ((err != ESP_ERR_TIMEOUT && err != ESP_ERR_NOT_FOUND) || *drive) {
        return err;
    }

    /* The prototype's EEPROM responds but has no valid header. The BSP only
     * allows that exception on an explicit slot. Never guess between modules. */
    mosaico_module_mgr_info_t info;
    for (int i = 0; i < MOSAICO_MODULE_MGR_SLOT_COUNT; ++i) {
        esp_err_t status = mosaico_module_mgr_get_info((mosaico_module_mgr_slot_t)i, &info);
        if (status != ESP_OK) {
            return status;
        }
        if (info.presence == MOSAICO_MODULE_PRESENCE_ABSENT) {
            continue;
        }
        if (info.presence != MOSAICO_MODULE_PRESENCE_PRESENT ||
                info.owner_state != MOSAICO_MODULE_OWNER_FREE ||
                info.descriptor_state != MOSAICO_MODULE_DESCRIPTOR_INVALID ||
                info.last_error != ESP_ERR_INVALID_RESPONSE ||
                config.slot != MOSAICO_MODULE_MGR_SLOT_AUTO) {
            return err;
        }
        config.slot = info.slot;
    }
    if (config.slot == MOSAICO_MODULE_MGR_SLOT_AUTO) {
        return err;
    }
    config.allow_invalid_descriptor = true;
    return mosaico_drive_gen_open(&config, drive);
}
