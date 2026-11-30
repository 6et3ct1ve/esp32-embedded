#include <stdint.h>
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define DEBOUNCE_TIME_MS UINT32_C(50)
#define SHORT_PRESS_MAX_MS UINT32_C(500)
#define LONG_PRESS_MAX_MS UINT32_C(1500)
#define INPUT_TIMEOUT_MS UINT32_C(3000)
#define OPEN_TIME_MS UINT32_C(3000)

void app_main(void) {}
