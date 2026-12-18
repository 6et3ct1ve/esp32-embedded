#pragma once

#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_err.h"
#include "hal/adc_types.h"

/** @brief One calibrated ADC channel. */
typedef struct {
    adc_oneshot_unit_handle_t adc_handle;
    adc_cali_handle_t cali_handle;
    adc_channel_t channel;
} adc_reader_t;

/**
 * @brief Creates the ADC unit, configures the channel at 12 dB attenuation and calibration.
 *
 * @return ESP_OK, or the driver error; ESP_ERR_NOT_SUPPORTED means no calibration eFuse.
 */
esp_err_t adc_reader_init(adc_reader_t *reader, adc_unit_t unit, adc_channel_t channel);

/**
 * @brief Averages several raw samples and converts them to millivolts.
 *
 * @param[out] voltage_mv Calibrated voltage, set only on ESP_OK.
 * @return ESP_OK, or the driver error.
 * @note Not thread-safe: call from one task only.
 */
esp_err_t adc_reader_read_mv(const adc_reader_t *reader, int *voltage_mv);
