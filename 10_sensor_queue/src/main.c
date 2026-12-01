#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#define FIRST_PRODUCER_PERIOD_MS UINT32_C(100)
#define SECOND_PRODUCER_PERIOD_MS UINT32_C(200)
#define PRODUCER_TIMEOUT_MS UINT32_C(50)
#define CONSUMER_TIMEOUT_MS UINT32_C(250)
#define SILENCE_PERIODS UINT32_C(3)

#define SECOND_PRODUCER_PRIORITY ((UBaseType_t)(tskIDLE_PRIORITY + 2))
#define FIRST_PRODUCER_PRIORITY ((UBaseType_t)(tskIDLE_PRIORITY + 3))
#define CONSUMER_PRIORITY ((UBaseType_t)(tskIDLE_PRIORITY + 4))

static const uint32_t kTaskStackSizeBytes = 3072;
static const uint32_t kStatsPeriodMs = 10000;

static const UBaseType_t kQueueLength = 10;

static const BaseType_t kAppCore = 1;

// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(PRODUCER_TIMEOUT_MS < FIRST_PRODUCER_PERIOD_MS,
              "producer timeout must be shorter than the shortest period");
// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(pdMS_TO_TICKS(PRODUCER_TIMEOUT_MS) > 0, "producer timeout must be at least one tick");
// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(CONSUMER_PRIORITY > FIRST_PRODUCER_PRIORITY && CONSUMER_PRIORITY > SECOND_PRODUCER_PRIORITY,
              "consumer must preempt producers");
// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(FIRST_PRODUCER_PRIORITY > SECOND_PRODUCER_PRIORITY,
              "shorter period must have higher priority (rate monotonic)");
// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(CONSUMER_TIMEOUT_MS < SILENCE_PERIODS * FIRST_PRODUCER_PERIOD_MS,
              "consumer must check silence more often than the shortest silence window");

typedef enum {
    kSensorFirst,
    kSensorSecond,
    kSensorCount,
} SensorId;

typedef struct {
    SensorId sensor;
    uint32_t seq;
    uint8_t value;
    TickType_t timestampTicks;
} SensorReading;

typedef struct {
    SensorId sensor;
    uint32_t periodMs;
    UBaseType_t priority;
    const char* name;
} ProducerConfig;

typedef struct {
    uint32_t nextSeq;
    uint32_t received;
    uint32_t lost;
    TickType_t lastRxTicks;
    bool silent;
} SensorState;

static const ProducerConfig kProducerConfigs[] = {
    [kSensorFirst] = {.sensor = kSensorFirst,
                      .periodMs = FIRST_PRODUCER_PERIOD_MS,
                      .priority = FIRST_PRODUCER_PRIORITY,
                      .name = "ProducerFirst"},
    [kSensorSecond] = {.sensor = kSensorSecond,
                       .periodMs = SECOND_PRODUCER_PERIOD_MS,
                       .priority = SECOND_PRODUCER_PRIORITY,
                       .name = "ProducerSecond"},
};

// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(sizeof(kProducerConfigs) / sizeof(kProducerConfigs[0]) == kSensorCount,
              "kProducerConfigs must have one row per sensor");

static QueueHandle_t sensorQueueHandle = NULL;

static void producerTask(void* params) {
    const ProducerConfig* config = params;
    TickType_t lastWake = xTaskGetTickCount();
    const TickType_t period = pdMS_TO_TICKS(config->periodMs);
    uint32_t seq = 0;
    while (true) {
        xTaskDelayUntil(&lastWake, period);
        const SensorReading reading = {
            .sensor = config->sensor,
            .seq = seq,
            .value = (uint8_t)esp_random(),
            .timestampTicks = xTaskGetTickCount(),
        };
        ++seq;
        const BaseType_t result = xQueueSend(sensorQueueHandle, &reading, pdMS_TO_TICKS(PRODUCER_TIMEOUT_MS));
        if (result != pdPASS) {
            printf("[%s] Queue full, reading dropped...\n", config->name);
        }
    }
}

static const char* sensorName(SensorId sensorId) {
    switch (sensorId) {
        case kSensorFirst:
            return "First";
        case kSensorSecond:
            return "Second";
        case kSensorCount:
            break;
    }
    return "Unknown";
}

// cppcheck assumes uint32_t is unsigned int; on Xtensa it is unsigned long, so PRIu32 ("lu") is correct.
static void handleReading(SensorState* state, const SensorReading* reading) {
    if (reading->seq > state->nextSeq) {
        const uint32_t gap = reading->seq - state->nextSeq;
        state->lost += gap;
        // cppcheck-suppress invalidPrintfArgType_uint
        printf("[Consumer] Sensor %s: %" PRIu32 " readings lost...\n", sensorName(reading->sensor), gap);
    }
    state->nextSeq = reading->seq + 1;
    ++state->received;
    state->lastRxTicks = xTaskGetTickCount();
    if (state->silent) {
        state->silent = false;
        printf("[Consumer] Sensor %s: back online...\n", sensorName(reading->sensor));
    }
    // cppcheck-suppress invalidPrintfArgType_uint
    printf("[Consumer] Sensor %s: #%" PRIu32 " value %" PRIu8 ", read at %" PRIu32 " ms...\n",
           sensorName(reading->sensor), reading->seq, reading->value, pdTICKS_TO_MS(reading->timestampTicks));
}

static void checkSilence(SensorState states[]) {
    const TickType_t now = xTaskGetTickCount();
    for (size_t i = 0; i < kSensorCount; ++i) {
        const uint32_t windowMs = SILENCE_PERIODS * kProducerConfigs[i].periodMs;
        if (!states[i].silent && now - states[i].lastRxTicks >= pdMS_TO_TICKS(windowMs)) {
            states[i].silent = true;
            // cppcheck-suppress invalidPrintfArgType_uint
            printf("[Consumer] Sensor %s: no data for %" PRIu32 " ms...\n", sensorName((SensorId)i), windowMs);
        }
    }
}

static void printStats(const SensorState states[], UBaseType_t peakDepth) {
    for (size_t i = 0; i < kSensorCount; ++i) {
        // cppcheck-suppress invalidPrintfArgType_uint
        printf("[Stats] Sensor %s: received %" PRIu32 ", lost %" PRIu32 "...\n", sensorName((SensorId)i),
               states[i].received, states[i].lost);
    }
    printf("[Stats] Queue peak %u of %u...\n", (unsigned)peakDepth, (unsigned)kQueueLength);
}

static void consumerTask(void* params) {
    (void)params;
    SensorState states[kSensorCount] = {0};
    const TickType_t start = xTaskGetTickCount();
    for (size_t i = 0; i < kSensorCount; ++i) {
        states[i].lastRxTicks = start;
    }
    const TickType_t statsPeriod = pdMS_TO_TICKS(kStatsPeriodMs);
    TickType_t lastStatsTicks = start;
    UBaseType_t peakDepth = 0;
    while (true) {
        SensorReading reading = {0};
        const BaseType_t result = xQueueReceive(sensorQueueHandle, &reading, pdMS_TO_TICKS(CONSUMER_TIMEOUT_MS));
        if (result == pdPASS) {
            const UBaseType_t depth = uxQueueMessagesWaiting(sensorQueueHandle) + 1;
            if (depth > peakDepth) {
                peakDepth = depth;
            }
            if (reading.sensor < kSensorCount) {
                handleReading(&states[reading.sensor], &reading);
            } else {
                printf("[Consumer] Unknown sensor %d, reading dropped...\n", reading.sensor);
            }
        }
        checkSilence(states);
        if (xTaskGetTickCount() - lastStatsTicks >= statsPeriod) {
            lastStatsTicks += statsPeriod;
            printStats(states, peakDepth);
        }
    }
}

static void createTask(TaskFunction_t taskFunction, const char* taskName, uint32_t stackSizeBytes, void* params,
                       UBaseType_t priority, TaskHandle_t* taskHandle) {
    const BaseType_t result =
        xTaskCreatePinnedToCore(taskFunction, taskName, stackSizeBytes, params, priority, taskHandle, kAppCore);
    if (result != pdPASS) {
        printf("Failed to create task %s...\n", taskName);
        abort();
    }
}

void app_main(void) {
    sensorQueueHandle = xQueueCreate(kQueueLength, sizeof(SensorReading));
    if (sensorQueueHandle == NULL) {
        printf("Failed to create sensor queue...\n");
        abort();
    }
    createTask(consumerTask, "Consumer", kTaskStackSizeBytes, NULL, CONSUMER_PRIORITY, NULL);
    const size_t producerCount = sizeof(kProducerConfigs) / sizeof(kProducerConfigs[0]);
    for (size_t i = 0; i < producerCount; ++i) {
        const ProducerConfig* config = &kProducerConfigs[i];
        if (config->sensor != (SensorId)i || config->name == NULL) {
            printf("Invalid producer config at row %zu...\n", i);
            abort();
        }
        createTask(producerTask, config->name, kTaskStackSizeBytes, (void*)config, config->priority, NULL);
    }
}
