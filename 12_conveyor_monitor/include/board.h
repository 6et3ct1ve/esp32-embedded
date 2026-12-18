#pragma once

/**
 * @file board.h
 * @brief Pin map of the conveyor stand. Included only by main.c.
 */

#include <stdint.h>

#include "hal/adc_types.h"
#include "soc/gpio_num.h"

#define PART_BUTTON_GPIO GPIO_NUM_17
#define ESTOP_BUTTON_GPIO GPIO_NUM_0  ///< BOOT button
#define ALARM_LED_GPIO GPIO_NUM_16

#define BUTTON_PRESSED_LEVEL ((int)0)
#define ALARM_LED_ON_LEVEL UINT32_C(1)

#define POT_ADC_UNIT ADC_UNIT_1
#define POT_ADC_CHANNEL ADC_CHANNEL_4  ///< GPIO5

// NOLINTNEXTLINE(readability-implicit-bool-conversion): C comparison yields int
static_assert(PART_BUTTON_GPIO != ESTOP_BUTTON_GPIO && PART_BUTTON_GPIO != ALARM_LED_GPIO &&
                  ESTOP_BUTTON_GPIO != ALARM_LED_GPIO,
              "board pins must be distinct");
