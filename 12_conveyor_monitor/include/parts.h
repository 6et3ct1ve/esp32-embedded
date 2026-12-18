#pragma once

#include <stdatomic.h>
#include <stdint.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/gpio_num.h"

/** @brief Call order: parts_init, create parts_rearm_task, gpio_install_isr_service, parts_start. */
typedef struct {
    atomic_uint_least32_t count;
    gpio_num_t gpio;
    const atomic_bool *halted;  ///< owned elsewhere; once set, the interrupt stays off
    TaskHandle_t rearm_task;
} parts_t;

esp_err_t parts_init(parts_t *parts, gpio_num_t gpio, const atomic_bool *halted);

/** @brief Task function; arg is the parts_t *. */
void parts_rearm_task(void *arg);

/** @brief The rearm task and the ISR service must already exist. */
esp_err_t parts_start(parts_t *parts, TaskHandle_t rearm_task);

/** @brief Parts since start; uint32_t overflow is allowed. */
uint32_t parts_count(const parts_t *parts);
