#include "tamper.h"

#include <stdint.h>

#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "esp_check.h"
#include "esp_err.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define DEBOUNCE_MS UINT32_C(30)
#define DEBOUNCE_POLL_MS UINT32_C(10)

#define TAMPER_ACTIVE_LEVEL ((int)0)

// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(DEBOUNCE_MS < TAMPER_RELEASE_TIMEOUT_MS, "debounce must fit in the release timeout");
// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(pdMS_TO_TICKS(DEBOUNCE_POLL_MS) > 0, "poll step must be at least one tick");

static const char *const TAG = "tamper";

esp_err_t tamper_init(const gpio_num_t gpio) {
    const gpio_config_t io_config = {
        .pin_bit_mask = 1ULL << gpio,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    return gpio_config(&io_config);
}

bool tamper_wait_released(const gpio_num_t gpio) {
    uint32_t stable_ms = 0;
    for (uint32_t waited_ms = 0; waited_ms < TAMPER_RELEASE_TIMEOUT_MS; waited_ms += DEBOUNCE_POLL_MS) {
        vTaskDelay(pdMS_TO_TICKS(DEBOUNCE_POLL_MS));
        if (gpio_get_level(gpio) != TAMPER_ACTIVE_LEVEL) {
            stable_ms += DEBOUNCE_POLL_MS;
        } else {
            stable_ms = 0;
        }
        if (stable_ms >= DEBOUNCE_MS) {
            return true;
        }
    }
    return false;
}

esp_err_t tamper_arm_wakeup(const gpio_num_t gpio) {
    ESP_RETURN_ON_ERROR(esp_sleep_enable_ext0_wakeup(gpio, TAMPER_ACTIVE_LEVEL), TAG, "ext0");
    ESP_RETURN_ON_ERROR(rtc_gpio_pullup_en(gpio), TAG, "rtc pull-up");
    ESP_RETURN_ON_ERROR(rtc_gpio_pulldown_dis(gpio), TAG, "rtc pull-down");
    return ESP_OK;
}
