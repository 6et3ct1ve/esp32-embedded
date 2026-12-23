#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "soc/gpio_num.h"

#define TAMPER_RELEASE_TIMEOUT_MS UINT32_C(3000)

/** @brief Call on every boot: after EXT0 the pin stays in the RTC mux. */
esp_err_t tamper_init(gpio_num_t gpio);

/** @return false if held longer than TAMPER_RELEASE_TIMEOUT_MS. */
bool tamper_wait_released(const gpio_num_t gpio);

/** @brief Only after tamper_wait_released() returned true: EXT0 wakes on level. */
esp_err_t tamper_arm_wakeup(const gpio_num_t gpio);
