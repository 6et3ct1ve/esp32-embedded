#pragma once

#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_err.h"
#include "hal/adc_types.h"

typedef struct {
    adc_oneshot_unit_handle_t adc_handle;
    adc_cali_handle_t cali_handle;
    adc_channel_t channel;
} adc_reader_t;

/**
 * @brief Attenuation 12 dB: input range up to about 3.1 V.
 * @return ESP_ERR_NOT_SUPPORTED: calibration eFuse not burnt.
 */
esp_err_t adc_reader_init(adc_reader_t *reader, adc_unit_t unit, adc_channel_t channel);

/**
 * @param[out] voltage_mv Set only on ESP_OK.
 * @note Not thread-safe: call from one task only.
 */
esp_err_t adc_reader_read_mv(const adc_reader_t *reader, int *voltage_mv);
