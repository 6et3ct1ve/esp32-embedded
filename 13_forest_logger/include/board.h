#pragma once

/**
 * @file board.h
 * @brief Pin map of the forest logger. Included only by main.c.
 */

#include "hal/adc_types.h"
#include "soc/gpio_num.h"

#define TAMPER_BUTTON_GPIO GPIO_NUM_17  ///< RTC GPIO: EXT0 wakeup
#define TAMPER_ACTIVE_LEVEL ((int)0)

#define POT_ADC_UNIT ADC_UNIT_1
#define POT_ADC_CHANNEL ADC_CHANNEL_4  ///< GPIO5
