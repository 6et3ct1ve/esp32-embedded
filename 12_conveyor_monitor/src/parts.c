#include "parts.h"

#include <stdatomic.h>
#include <stdint.h>

#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define DEBOUNCE_MS UINT32_C(30)
#define DEBOUNCE_POLL_MS UINT32_C(5)
#define RELEASED_LEVEL ((int)1)

// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(DEBOUNCE_POLL_MS < DEBOUNCE_MS, "poll step must be shorter than debounce");
// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(pdMS_TO_TICKS(DEBOUNCE_POLL_MS) > 0, "poll step must be at least one tick");

static void IRAM_ATTR parts_isr(void *arg) {
    parts_t *parts = arg;
    (void)gpio_intr_disable(parts->gpio);
    if (!atomic_load(parts->halted)) {
        atomic_fetch_add(&parts->count, 1);
    }
    BaseType_t woken = pdFALSE;
    vTaskNotifyGiveFromISR(parts->rearm_task, &woken);
    portYIELD_FROM_ISR(woken);
}

esp_err_t parts_init(parts_t *parts, gpio_num_t gpio, const atomic_bool *halted) {
    atomic_init(&parts->count, 0);
    parts->gpio = gpio;
    parts->halted = halted;
    parts->rearm_task = NULL;
    const gpio_config_t io_config = {
        .pin_bit_mask = 1ULL << gpio,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    return gpio_config(&io_config);
}

static void wait_released(const parts_t *parts) {
    uint32_t stable_ms = 0;
    while (stable_ms < DEBOUNCE_MS) {
        vTaskDelay(pdMS_TO_TICKS(DEBOUNCE_POLL_MS));
        if (gpio_get_level(parts->gpio) == RELEASED_LEVEL) {
            stable_ms += DEBOUNCE_POLL_MS;
        } else {
            stable_ms = 0;
        }
    }
}

void parts_rearm_task(void *arg) {
    parts_t *parts = arg;
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        wait_released(parts);
        if (!atomic_load(parts->halted)) {
            (void)gpio_intr_enable(parts->gpio);
        }
    }
}

esp_err_t parts_start(parts_t *parts, TaskHandle_t rearm_task) {
    parts->rearm_task = rearm_task;
    return gpio_isr_handler_add(parts->gpio, parts_isr, parts);
}

uint32_t parts_count(const parts_t *parts) { return atomic_load(&parts->count); }
