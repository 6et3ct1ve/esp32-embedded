#pragma once

#include <stdatomic.h>
#include <stdint.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "report.h"
#include "soc/gpio_num.h"

/** @brief Copied by estop_init: may live on the caller's stack. */
typedef struct {
    gpio_num_t button_gpio;
    gpio_num_t led_gpio;
    uint32_t led_on_level;  ///< 0 or 1
} estop_config_t;

/** @brief Call order: estop_init first (others take the flag), create estop_task, ISR service, estop_start. */
typedef struct {
    atomic_bool halted;  ///< written only by the ISR or estop_start; latched until reset
    gpio_num_t button_gpio;
    gpio_num_t led_gpio;
    uint32_t led_on_level;
    report_t *report;
    TaskHandle_t task;
} estop_t;

/** @brief The report must outlive the e-stop. */
esp_err_t estop_init(estop_t *estop, const estop_config_t *config, report_t *report);

const atomic_bool *estop_halted_flag(const estop_t *estop);

/** @brief Task function; arg is the estop_t *. */
void estop_task(void *arg);

/** @brief Halts at once if the button is already pressed: a held button gives no edge. */
esp_err_t estop_start(estop_t *estop, TaskHandle_t task);
