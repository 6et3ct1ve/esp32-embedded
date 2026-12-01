#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define DEBOUNCE_TIME_MS UINT32_C(50)
#define SHORT_PRESS_MAX_MS UINT32_C(500)
#define LONG_PRESS_MAX_MS UINT32_C(1500)
#define INPUT_TIMEOUT_MS UINT32_C(3000)
#define OPEN_TIME_MS UINT32_C(3000)

#define BUTTON_TASK_PRIORITY ((UBaseType_t)(tskIDLE_PRIORITY + 2))
#define SAFE_TASK_PRIORITY ((UBaseType_t)(tskIDLE_PRIORITY + 3))

#define EDGE_QUEUE_LENGTH ((UBaseType_t)16)
#define EVENT_QUEUE_LENGTH ((UBaseType_t)8)

static const int kButtonPressedLevel = 0;

static const gpio_num_t kLedGpio = GPIO_NUM_16;
static const gpio_num_t kButtonGpio = GPIO_NUM_17;

static const uint32_t kTaskStackSizeBytes = 3072;

static const char* const kTag = "safe";

static const BaseType_t kAppCore = 1;

// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(DEBOUNCE_TIME_MS < SHORT_PRESS_MAX_MS, "debounce window must be shorter than a short press");
// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(SHORT_PRESS_MAX_MS < LONG_PRESS_MAX_MS, "short press must be shorter than a long press");
// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(LONG_PRESS_MAX_MS < INPUT_TIMEOUT_MS, "long press must be shorter than the input timeout");
// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(BUTTON_TASK_PRIORITY < SAFE_TASK_PRIORITY, "safe priority must be higher than button priority");
// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(pdMS_TO_TICKS(DEBOUNCE_TIME_MS) > 0, "debounce window must be at least one tick");

typedef enum {
    kEventPress,
    kEventShort,
    kEventLong,
    kEventTooLong,
    kEventTimeout,
    kEventCount,
} SafeEvent;

typedef enum {
    kStateLocked,
    kStateGotShort1,
    kStateGotShort2,
    kStateOpen,
    kStateCount,
} SafeState;

typedef enum {
    kActionIgnore,
    kActionAdvance,
    kActionReject,
    kActionRestartTimeout,
} SafeAction;

typedef struct {
    SafeAction action;
    SafeState next;
} SafeTransition;

typedef struct {
    const char* name;
    TickType_t timeout;
    uint32_t ledLevel;
} SafeStateInfo;

static const SafeStateInfo kStateInfos[] = {
    [kStateLocked] = {.name = "Locked", .timeout = portMAX_DELAY, .ledLevel = 0},
    [kStateGotShort1] = {.name = "GotShort1", .timeout = pdMS_TO_TICKS(INPUT_TIMEOUT_MS), .ledLevel = 0},
    [kStateGotShort2] = {.name = "GotShort2", .timeout = pdMS_TO_TICKS(INPUT_TIMEOUT_MS), .ledLevel = 0},
    [kStateOpen] = {.name = "Open", .timeout = pdMS_TO_TICKS(OPEN_TIME_MS), .ledLevel = 1},
};

// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(sizeof(kStateInfos) / sizeof(kStateInfos[0]) == kStateCount, "kStateInfos must have one row per state");

static const SafeTransition kTransitions[kStateCount][kEventCount] = {
    [kStateLocked] =
        {
            [kEventShort] = {kActionAdvance, kStateGotShort1},
            [kEventLong] = {kActionReject, kStateLocked},
            [kEventTooLong] = {kActionReject, kStateLocked},
        },
    [kStateGotShort1] =
        {
            [kEventPress] = {kActionRestartTimeout, kStateGotShort1},
            [kEventShort] = {kActionAdvance, kStateGotShort2},
            [kEventLong] = {kActionReject, kStateLocked},
            [kEventTooLong] = {kActionReject, kStateLocked},
            [kEventTimeout] = {kActionReject, kStateLocked},
        },
    [kStateGotShort2] =
        {
            [kEventPress] = {kActionRestartTimeout, kStateGotShort2},
            [kEventShort] = {kActionReject, kStateLocked},
            [kEventLong] = {kActionAdvance, kStateOpen},
            [kEventTooLong] = {kActionReject, kStateLocked},
            [kEventTimeout] = {kActionReject, kStateLocked},
        },
    [kStateOpen] =
        {
            [kEventTimeout] = {kActionAdvance, kStateLocked},
        },
};

static const char* eventName(SafeEvent event) {
    switch (event) {
        case kEventPress:
            return "Press";
        case kEventShort:
            return "Short";
        case kEventLong:
            return "Long";
        case kEventTooLong:
            return "TooLong";
        case kEventTimeout:
            return "Timeout";
        case kEventCount:
            break;
    }
    return "Unknown";
}

typedef struct {
    SafeState state;
    TickType_t timeoutStartTicks;
    bool pressArmed;
} SafeFsm;

static uint8_t eventQueueStorage[EVENT_QUEUE_LENGTH * sizeof(SafeEvent)];
static StaticQueue_t eventQueueControl;
static QueueHandle_t eventQueue = NULL;

static uint8_t edgeQueueStorage[EDGE_QUEUE_LENGTH * sizeof(gpio_num_t)];
static StaticQueue_t edgeQueueControl;
static QueueHandle_t edgeQueue = NULL;

static atomic_bool eventLost = false;

static void enterState(SafeFsm* fsm, SafeState state) {
    fsm->state = state;
    fsm->timeoutStartTicks = xTaskGetTickCount();
    ESP_ERROR_CHECK(gpio_set_level(kLedGpio, kStateInfos[state].ledLevel));
}

static TickType_t ticksLeft(const SafeFsm* fsm) {
    const TickType_t timeout = kStateInfos[fsm->state].timeout;
    if (timeout == portMAX_DELAY) {
        return timeout;
    }
    const TickType_t elapsed = xTaskGetTickCount() - fsm->timeoutStartTicks;
    if (elapsed >= timeout) {
        return 0;
    }
    return timeout - elapsed;
}

static void dispatch(SafeFsm* fsm, SafeEvent event) {
    if (fsm->state >= kStateCount || event >= kEventCount) {
        ESP_LOGE(kTag, "Invalid state %d or event %d", (int)fsm->state, (int)event);
        return;
    }
    if (event == kEventPress) {
        // NOLINTNEXTLINE(readability-implicit-bool-conversion): false positive in C23, fixed in clang-tidy 20 (#113639)
        fsm->pressArmed = (fsm->state != kStateOpen);
    } else if (event == kEventShort || event == kEventLong || event == kEventTooLong) {
        if (!fsm->pressArmed) {
            ESP_LOGI(kTag, "%s: %s without its press ignored", kStateInfos[fsm->state].name, eventName(event));
            return;
        }
        fsm->pressArmed = false;
    }
    const SafeTransition* transition = &kTransitions[fsm->state][event];
    switch (transition->action) {
        case kActionIgnore:
            ESP_LOGI(kTag, "%s: %s ignored", kStateInfos[fsm->state].name, eventName(event));
            break;
        case kActionRestartTimeout:
            fsm->timeoutStartTicks = xTaskGetTickCount();
            ESP_LOGI(kTag, "%s: %s, timeout restarted", kStateInfos[fsm->state].name, eventName(event));
            break;
        case kActionAdvance:
            ESP_LOGI(kTag, "%s --%s--> %s", kStateInfos[fsm->state].name, eventName(event),
                     kStateInfos[transition->next].name);
            enterState(fsm, transition->next);
            break;
        case kActionReject:
            ESP_LOGW(kTag, "%s --%s--> %s", kStateInfos[fsm->state].name, eventName(event),
                     kStateInfos[transition->next].name);
            enterState(fsm, transition->next);
            break;
    }
}

static void safeTask(void* params) {
    (void)params;
    SafeFsm fsm = {0};
    enterState(&fsm, kStateLocked);
    while (true) {
        SafeEvent event = kEventTimeout;
        const BaseType_t result = xQueueReceive(eventQueue, &event, ticksLeft(&fsm));
        if (result != pdPASS) {
            event = kEventTimeout;
        }
        if (atomic_exchange(&eventLost, false) && fsm.state != kStateOpen) {
            ESP_LOGW(kTag, "%s: event lost, input reset", kStateInfos[fsm.state].name);
            fsm.pressArmed = false;
            enterState(&fsm, kStateLocked);
            continue;
        }
        dispatch(&fsm, event);
    }
}

static void IRAM_ATTR buttonIsr(void* arg) {
    const gpio_num_t gpio = (gpio_num_t)(uintptr_t)arg;
    BaseType_t higherPriorityTaskWoker = pdFALSE;
    (void)xQueueSendFromISR(
        edgeQueue, &gpio,
        &higherPriorityTaskWoker);  // Full queue drops the edge: the task reads the pin level after the quiet window.
    portYIELD_FROM_ISR(higherPriorityTaskWoker);
}

static SafeEvent classifyPress(uint32_t durationMs) {
    if (durationMs < SHORT_PRESS_MAX_MS) {
        return kEventShort;
    }
    if (durationMs <= LONG_PRESS_MAX_MS) {
        return kEventLong;
    }
    return kEventTooLong;
}

static void sendEvent(SafeEvent event) {
    if (xQueueSend(eventQueue, &event, 0) != pdPASS) {
        atomic_store(&eventLost, true);
        ESP_LOGW(kTag, "Event queue full, %s dropped", eventName(event));
    }
}

static void buttonTask(void* params) {
    (void)params;
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    // NOLINTNEXTLINE(performance-no-int-to-ptr): arg carries the pin number, never dereferenced (ESP-IDF idiom)
    ESP_ERROR_CHECK(gpio_isr_handler_add(kButtonGpio, buttonIsr, (void*)(uintptr_t)kButtonGpio));
    int level = gpio_get_level(kButtonGpio);
    TickType_t pressStartTicks = 0;
    while (true) {
        gpio_num_t gpio = kButtonGpio;
        if (xQueueReceive(edgeQueue, &gpio, portMAX_DELAY) != pdPASS) {
            continue;
        }
        while (xQueueReceive(edgeQueue, &gpio, pdMS_TO_TICKS(DEBOUNCE_TIME_MS)) == pdPASS) {
            // Bounce: keep draining edges until the line is quiet for the whole window.
        }
        const int nowLevel = gpio_get_level(kButtonGpio);
        if (nowLevel == level) {
            continue;
        }
        level = nowLevel;
        if (level == kButtonPressedLevel) {
            pressStartTicks = xTaskGetTickCount();
            sendEvent(kEventPress);
        } else {
            const uint32_t durationMs = pdTICKS_TO_MS(xTaskGetTickCount() - pressStartTicks);
            sendEvent(classifyPress(durationMs));
        }
    }
}

static void initGpio(void) {
    const gpio_config_t ledConfig = {
        .pin_bit_mask = 1ULL << kLedGpio,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&ledConfig));
    const gpio_config_t buttonConfig = {
        .pin_bit_mask = 1ULL << kButtonGpio,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_ANYEDGE,
    };
    ESP_ERROR_CHECK(gpio_config(&buttonConfig));
}

static void createTask(TaskFunction_t taskFunction, const char* taskName, uint32_t stackSizeBytes, void* params,
                       UBaseType_t priority, TaskHandle_t* taskHandle) {
    const BaseType_t result =
        xTaskCreatePinnedToCore(taskFunction, taskName, stackSizeBytes, params, priority, taskHandle, kAppCore);
    if (result != pdPASS) {
        ESP_LOGE(kTag, "Failed to create task %s...", taskName);
        abort();
    }
}

void app_main(void) {
    edgeQueue = xQueueCreateStatic(EDGE_QUEUE_LENGTH, sizeof(gpio_num_t), edgeQueueStorage, &edgeQueueControl);
    if (edgeQueue == NULL) {
        ESP_LOGE(kTag, "Failed to create edge queue...");
        abort();
    }
    eventQueue = xQueueCreateStatic(EVENT_QUEUE_LENGTH, sizeof(SafeEvent), eventQueueStorage, &eventQueueControl);
    if (eventQueue == NULL) {
        ESP_LOGE(kTag, "Failed to create event queue...");
        abort();
    }
    initGpio();
    createTask(safeTask, "Safe", kTaskStackSizeBytes, NULL, SAFE_TASK_PRIORITY, NULL);
    createTask(buttonTask, "Button", kTaskStackSizeBytes, NULL, BUTTON_TASK_PRIORITY, NULL);
}
