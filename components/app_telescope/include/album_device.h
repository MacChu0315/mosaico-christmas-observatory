// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "app_telescope.h"
#include "esp_err.h"

/** Attach the runtime AI button and device-local album to the boot platform. */
esp_err_t album_device_init(app_telescope_platform_t *platform);
