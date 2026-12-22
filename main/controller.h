// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "app_config.h"
#include "esp_gsp.h"

esp_err_t controller_connect(const app_config_wifi_t *wifi);
esp_err_t controller_start(esp_gsp_handle_t ui, esp_err_t network);
