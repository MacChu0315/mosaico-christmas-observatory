// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "mosaico_module_drive_gen.h"

/* As with the BSP open call, the caller must close any non-null handle on error. */
esp_err_t crank_open(mosaico_drive_gen_handle_t *drive);
