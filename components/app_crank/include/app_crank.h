// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "app_telescope.h"
#include "esp_err.h"

/** Read-only telescope platform for the crank on either side. Valid until reboot. */
const app_telescope_platform_t *app_crank_platform(void);

/** Start polling the crank on either side from the application startup task. */
esp_err_t app_crank_start(void);
