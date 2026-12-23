#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "driver/uart.h"
#include "esp_attr.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "adc_reader.h"
#include "board.h"
#include "sample_log.h"
#include "tamper.h"

#define ROUTINE_PERIOD_MS UINT64_C(10000)
#define US_PER_MS UINT64_C(1000)
#define ACK_WAIT_MS UINT32_C(4000)
#define COMM_TIMEOUT_MS UINT32_C(10000)  // a hung link must not keep the logger awake

#define COMM_TASK_PRIORITY ((UBaseType_t)(tskIDLE_PRIORITY + 3))
#define COMM_TASK_STACK_BYTES UINT32_C(4096)

#define CPU_MAX_MHZ ((int)160)
#define CPU_MIN_MHZ ((int)40)  // XTAL frequency

#define KNOWN_CAUSES (BIT(ESP_SLEEP_WAKEUP_UNDEFINED) | BIT(ESP_SLEEP_WAKEUP_TIMER) | BIT(ESP_SLEEP_WAKEUP_EXT0))

// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(TAMPER_RELEASE_TIMEOUT_MS < ROUTINE_PERIOD_MS, "a stuck button must not eat the whole period");
// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(COMM_TIMEOUT_MS > ACK_WAIT_MS, "comm timeout must cover the ack wait");

static const char *const TAG = "logger";

RTC_DATA_ATTR static uint32_t s_checks;
RTC_DATA_ATTR static sample_log_t s_samples;

static TaskHandle_t s_main_task;
static StackType_t s_comm_stack[COMM_TASK_STACK_BYTES];
static StaticTask_t s_comm_tcb;

static void console_flush(void) {
    (void)fflush(stdout);
    (void)uart_wait_tx_idle_polling((uart_port_t)CONFIG_ESP_CONSOLE_UART_NUM);
}

[[noreturn]] static void enter_deep_sleep(const bool arm_tamper) {
    ESP_ERROR_CHECK(esp_sleep_enable_timer_wakeup(ROUTINE_PERIOD_MS * US_PER_MS));
    if (arm_tamper) {
        ESP_ERROR_CHECK(tamper_arm_wakeup(TAMPER_BUTTON_GPIO));
    }
    console_flush();
    esp_deep_sleep_start();
}

static void routine_check(void) {
    s_checks++;
    adc_reader_t pot;
    esp_err_t err = adc_reader_init(&pot, POT_ADC_UNIT, POT_ADC_CHANNEL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "check #%" PRIu32 ": adc init failed: %s", s_checks, esp_err_to_name(err));
        return;
    }
    int voltage_mv = 0;
    err = adc_reader_read_mv(&pot, &voltage_mv);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "check #%" PRIu32 ": adc read failed: %s", s_checks, esp_err_to_name(err));
        return;
    }
    if (voltage_mv < 0 || voltage_mv > UINT16_MAX) {
        ESP_LOGE(TAG, "check #%" PRIu32 ": %d mV out of range", s_checks, voltage_mv);
        return;
    }
    sample_log_push(&s_samples, (uint16_t)voltage_mv);
    ESP_LOGI(TAG, "check #%" PRIu32 ": %d mV", s_checks, voltage_mv);
}

static void wait_for_ack(void) { vTaskDelay(pdMS_TO_TICKS(ACK_WAIT_MS)); }

static void send_report(void) {
    const uint32_t count = sample_log_count(&s_samples);
    ESP_LOGI(TAG, "checks: %" PRIu32 ", samples: %" PRIu32 " (oldest first, mV)", s_checks, count);
    for (uint32_t i = 0; i < count; i++) {
        (void)printf("%u\n", (unsigned int)sample_log_at(&s_samples, i));
    }
}

static void comm_task(void *arg) {
    (void)arg;
    ESP_LOGI(TAG, "connecting...");
    console_flush();
    wait_for_ack();
    send_report();
    ESP_LOGI(TAG, "data sent");
    (void)esp_pm_dump_locks(stdout);
    (void)xTaskNotifyGive(s_main_task);
    vTaskDelete(NULL);
}

static void handle_tamper(void) {
    ESP_LOGW(TAG, "tamper! %" PRIu32 " routine checks so far", s_checks);
    const esp_pm_config_t pm_config = {
        .light_sleep_enable = true,
        .min_freq_mhz = CPU_MIN_MHZ,
        .max_freq_mhz = CPU_MAX_MHZ,
    };
    ESP_ERROR_CHECK(esp_pm_configure(&pm_config));
    s_main_task = xTaskGetCurrentTaskHandle();
    (void)xTaskCreateStatic(comm_task, "comm", COMM_TASK_STACK_BYTES, NULL, COMM_TASK_PRIORITY, s_comm_stack,
                            &s_comm_tcb);
    if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(COMM_TIMEOUT_MS)) == 0) {
        ESP_LOGE(TAG, "comm task timed out, data kept for the next alarm");
        return;
    }
    s_checks = 0;
    sample_log_clear(&s_samples);
}

void app_main(void) {
    ESP_ERROR_CHECK(tamper_init(TAMPER_BUTTON_GPIO));
    const uint32_t causes = esp_sleep_get_wakeup_causes();
    if ((causes & BIT(ESP_SLEEP_WAKEUP_UNDEFINED)) != 0) {
        ESP_LOGI(TAG, "first boot");
    }
    if ((causes & BIT(ESP_SLEEP_WAKEUP_TIMER)) != 0) {
        routine_check();
    }
    if ((causes & BIT(ESP_SLEEP_WAKEUP_EXT0)) != 0) {
        handle_tamper();
    }
    if ((causes & KNOWN_CAUSES) == 0) {
        ESP_LOGE(TAG, "unexpected wakeup, causes 0x%08" PRIx32, causes);
    }
    const bool released = tamper_wait_released(TAMPER_BUTTON_GPIO);
    if (!released) {
        ESP_LOGW(TAG, "tamper held, timer-only wakeup");
    }
    enter_deep_sleep(released);
}
