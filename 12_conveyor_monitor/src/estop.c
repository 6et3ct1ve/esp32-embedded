#include "estop.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_check.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "report.h"

#define PRESSED_LEVEL ((int)0)
#define HALT_TEXT "SYSTEM HALTED!"
static const char *const TAG = "estop";

static void IRAM_ATTR estop_isr(void *arg) {
    estop_t *estop = arg;
    (void)gpio_intr_disable(estop->button_gpio);
    atomic_store(&estop->halted, true);
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(estop->task, &woken);
    portYIELD_FROM_ISR(woken);
}

esp_err_t estop_init(estop_t *estop, const estop_config_t *config, report_t *report) {
    atomic_init(&estop->halted, false);
    estop->button_gpio = config->button_gpio;
    estop->led_gpio = config->led_gpio;
    estop->led_on_level = config->led_on_level;
    estop->report = report;
    estop->task = NULL;

    const gpio_config_t button_config = {
        .pin_bit_mask = 1ULL << estop->button_gpio,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    const gpio_config_t led_config = {
        .pin_bit_mask = 1ULL << estop->led_gpio,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&button_config), TAG, "config button");
    ESP_RETURN_ON_ERROR(gpio_config(&led_config), TAG, "config led");
    ESP_RETURN_ON_ERROR(gpio_set_level(estop->led_gpio, estop->led_on_level ^ 1U), TAG, "led off");
    return ESP_OK;
}

const atomic_bool *estop_halted_flag(const estop_t *estop) { return &estop->halted; }

void estop_task(void *arg) {
    estop_t *estop = arg;
    (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    (void)gpio_set_level(estop->led_gpio, estop->led_on_level);
    while (report_write_halted(estop->report, HALT_TEXT) != REPORT_OK) {
        ESP_LOGE(TAG, "report busy, retrying");
    }
    ESP_LOGE(TAG, HALT_TEXT);
    for (;;) {
        vTaskSuspend(NULL);
    }
}

esp_err_t estop_start(estop_t *estop, TaskHandle_t task) {
    estop->task = task;
    ESP_RETURN_ON_ERROR(gpio_isr_handler_add(estop->button_gpio, estop_isr, estop), TAG, "add isr");
    if (gpio_get_level(estop->button_gpio) == PRESSED_LEVEL) {
        (void)gpio_intr_disable(estop->button_gpio);
        atomic_store(&estop->halted, true);
        (void)xTaskNotifyGive(estop->task);
    }
    return ESP_OK;
}
