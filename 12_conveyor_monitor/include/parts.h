#pragma once

#include <stdatomic.h>
#include <stdint.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/gpio_num.h"

/**
 * @brief Part sensor button: the ISR counts parts, a task re-enables the interrupt after debounce.
 *
 * Call order: parts_init, create parts_rearm_task, gpio_install_isr_service, parts_start.
 */
typedef struct {
    atomic_uint_least32_t count;
    gpio_num_t gpio;
    const atomic_bool *halted;  ///< owned elsewhere; once set, the interrupt stays off
    TaskHandle_t rearm_task;
} parts_t;

/** @brief Configures the pin as a pulled-up input with a falling-edge interrupt. */
esp_err_t parts_init(parts_t *parts, gpio_num_t gpio, const atomic_bool *halted);

/** @brief Task function; arg is the parts_t *. Re-enables the interrupt once the button is released. */
void parts_rearm_task(void *arg);

/** @brief Adds the ISR handler; the rearm task and the ISR service must exist. */
esp_err_t parts_start(parts_t *parts, TaskHandle_t rearm_task);

/** @brief Parts counted since start; uint32_t overflow is allowed. */
uint32_t parts_count(const parts_t *parts);
