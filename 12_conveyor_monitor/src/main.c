#include <inttypes.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "adc_reader.h"
#include "board.h"
#include "estop.h"
#include "parts.h"
#include "rate_window.h"
#include "report.h"

#define REPORT_PERIOD_MS UINT32_C(1000)
#define ADC_WAIT_TIMEOUT_MS UINT32_C(2000)
#define MS_PER_MINUTE UINT32_C(60000)

#define REPORT_TASK_PRIORITY ((UBaseType_t)(tskIDLE_PRIORITY + 3))
#define ADC_TASK_PRIORITY ((UBaseType_t)(tskIDLE_PRIORITY + 3))
#define REARM_TASK_PRIORITY ((UBaseType_t)(tskIDLE_PRIORITY + 4))
#define ESTOP_TASK_PRIORITY ((UBaseType_t)(tskIDLE_PRIORITY + 10))

#define REPORT_CORE ((BaseType_t)0)
#define ADC_CORE ((BaseType_t)1)
#define ISR_CORE ((BaseType_t)0)  // app_main installs the ISR service here

#define TASK_STACK_BYTES UINT32_C(3072)

// Worst case of both formats: max uint32_t values and min int voltage.
#define LONGEST_REPORT "parts=4294967295 rate=4294967295/min | adc=-2147483648 mV"

// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(REPORT_MUTEX_TIMEOUT_MS < REPORT_PERIOD_MS, "mutex wait must fit in a report period");
// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(REPORT_PERIOD_MS * RATE_WINDOW_PERIODS == MS_PER_MINUTE, "rate window must span one minute");
// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(ADC_WAIT_TIMEOUT_MS > REPORT_PERIOD_MS, "adc task must wait longer than a report period");
// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(ESTOP_TASK_PRIORITY > REARM_TASK_PRIORITY && REARM_TASK_PRIORITY > REPORT_TASK_PRIORITY &&
                  REARM_TASK_PRIORITY > ADC_TASK_PRIORITY,
              "e-stop above rearm, rearm above report and adc");
// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(sizeof(LONGEST_REPORT) <= REPORT_LEN, "report buffer too short for the longest line");

static const char *const TAG = "conveyor";

static report_t s_report;
static parts_t s_parts;
static estop_t s_estop;
static adc_reader_t s_pot;

static TaskHandle_t s_adc_task;

static StackType_t s_report_stack[TASK_STACK_BYTES];
static StackType_t s_parts_stack[TASK_STACK_BYTES];
static StackType_t s_estop_stack[TASK_STACK_BYTES];
static StackType_t s_pot_stack[TASK_STACK_BYTES];

static StaticTask_t s_report_tcb;
static StaticTask_t s_parts_tcb;
static StaticTask_t s_estop_tcb;
static StaticTask_t s_pot_tcb;

[[noreturn]] static void park_forever(void) {
    for (;;) {
        vTaskSuspend(NULL);
    }
}

static void report_task(void *arg) {
    (void)arg;
    rate_window_t window;
    rate_window_init(&window);
    TickType_t last_wake = xTaskGetTickCount();
    for (;;) {
        (void)xTaskDelayUntil(&last_wake, pdMS_TO_TICKS(REPORT_PERIOD_MS));
        const uint32_t total = parts_count(&s_parts);
        const uint32_t rate = rate_window_push(&window, total);
        char line[REPORT_LEN];
        // cppcheck-suppress invalidPrintfArgType_uint ; uint32_t is unsigned long on Xtensa
        (void)snprintf(line, sizeof(line), "parts=%" PRIu32 " rate=%" PRIu32 "/min", total, rate);
        switch (report_write_line(&s_report, line)) {
            case REPORT_OK:
                (void)xTaskNotifyGive(s_adc_task);
                break;
            case REPORT_BUSY:
                ESP_LOGW(TAG, "report busy, line skipped");
                break;
            case REPORT_HALTED:
                park_forever();
                break;
            case REPORT_ALREADY_APPENDED:
                break;
        }
    }
}

static void adc_task(void *arg) {
    (void)arg;
    for (;;) {
        if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ADC_WAIT_TIMEOUT_MS)) == 0) {
            if (atomic_load(estop_halted_flag(&s_estop))) {
                park_forever();
            }
            ESP_LOGW(TAG, "no report line from task 1");
            continue;
        }
        int voltage_mv = 0;
        char text[REPORT_LEN];
        if (adc_reader_read_mv(&s_pot, &voltage_mv) == ESP_OK) {
            (void)snprintf(text, sizeof(text), " | adc=%d mV", voltage_mv);
        } else {
            (void)snprintf(text, sizeof(text), " | adc=ERR");
        }
        switch (report_append(&s_report, text)) {
            case REPORT_OK: {
                char snapshot[REPORT_LEN];
                if (report_copy(&s_report, snapshot, sizeof(snapshot)) == REPORT_OK) {
                    ESP_LOGI(TAG, "%s", snapshot);
                }
                break;
            }
            case REPORT_BUSY:
                ESP_LOGW(TAG, "report busy, adc skipped");
                break;
            case REPORT_HALTED:
                park_forever();
                break;
            case REPORT_ALREADY_APPENDED:
                ESP_LOGW(TAG, "line already has adc: task order broken");
                break;
        }
    }
}

void app_main(void) {
    const estop_config_t estop_config = {
        .button_gpio = ESTOP_BUTTON_GPIO,
        .led_gpio = ALARM_LED_GPIO,
        .led_on_level = ALARM_LED_ON_LEVEL,
    };
    ESP_ERROR_CHECK(estop_init(&s_estop, &estop_config, &s_report));
    const atomic_bool *halted = estop_halted_flag(&s_estop);
    report_init(&s_report, halted);
    ESP_ERROR_CHECK(parts_init(&s_parts, PART_BUTTON_GPIO, halted));
    ESP_ERROR_CHECK(adc_reader_init(&s_pot, POT_ADC_UNIT, POT_ADC_CHANNEL));

    s_adc_task = xTaskCreateStaticPinnedToCore(adc_task, "adc", TASK_STACK_BYTES, NULL, ADC_TASK_PRIORITY, s_pot_stack,
                                               &s_pot_tcb, ADC_CORE);
    (void)xTaskCreateStaticPinnedToCore(report_task, "report", TASK_STACK_BYTES, NULL, REPORT_TASK_PRIORITY,
                                        s_report_stack, &s_report_tcb, REPORT_CORE);
    const TaskHandle_t rearm_handle =
        xTaskCreateStaticPinnedToCore(parts_rearm_task, "rearm", TASK_STACK_BYTES, &s_parts, REARM_TASK_PRIORITY,
                                      s_parts_stack, &s_parts_tcb, ISR_CORE);
    const TaskHandle_t estop_handle = xTaskCreateStaticPinnedToCore(
        estop_task, "estop", TASK_STACK_BYTES, &s_estop, ESTOP_TASK_PRIORITY, s_estop_stack, &s_estop_tcb, ISR_CORE);

    // No ESP_INTR_FLAG_IRAM: both ISRs call gpio_intr_disable, which is not in IRAM.
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(parts_start(&s_parts, rearm_handle));
    ESP_ERROR_CHECK(estop_start(&s_estop, estop_handle));

    ESP_LOGI(TAG, "ready");
}
