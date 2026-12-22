#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "soc/gpio_num.h"

#define TAMPER_RELEASE_TIMEOUT_MS UINT32_C(3000)

typedef struct {
    gpio_num_t gpio;
} tamper_t;

/** @brief Call on every boot: after EXT0 the pin stays in the RTC mux. */
esp_err_t tamper_init(tamper_t *tamper, gpio_num_t gpio);

/** @return false if held longer than TAMPER_RELEASE_TIMEOUT_MS. */
bool tamper_wait_released(const tamper_t *tamper);

/** @brief Only after tamper_wait_released() returned true: EXT0 wakes on level. */
esp_err_t tamper_arm_wakeup(const tamper_t *tamper);
