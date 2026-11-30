#include <stdint.h>
#include "driver/gpio.h"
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

static const gpio_num_t kLedGpio = GPIO_NUM_16;
static const gpio_num_t kButtonGpio = GPIO_NUM_17;

static const uint32_t kTaskStackSizeBytes = 3072;

static const BaseType_t kAppCore = 1;

void app_main(void) {}
