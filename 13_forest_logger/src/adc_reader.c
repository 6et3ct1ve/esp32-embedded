#include "adc_reader.h"

#include <stdint.h>

#include "esp_adc/adc_cali_scheme.h"
#include "esp_check.h"

#define ADC_SAMPLES INT32_C(16)
#define ADC_ATTEN ADC_ATTEN_DB_12
static const char *const TAG = "adc_reader";

esp_err_t adc_reader_init(adc_reader_t *reader, adc_unit_t unit, adc_channel_t channel) {
    // cppcheck-suppress unreadVariable ; assigned by ESP_GOTO_ON_ERROR
    esp_err_t ret = ESP_OK;
    adc_oneshot_unit_init_cfg_t config_unit = {.unit_id = unit};
    ESP_RETURN_ON_ERROR(adc_oneshot_new_unit(&config_unit, &reader->adc_handle), TAG, "create unit");
    adc_oneshot_chan_cfg_t config_channel = {.atten = ADC_ATTEN, .bitwidth = ADC_BITWIDTH_DEFAULT};
    ESP_GOTO_ON_ERROR(adc_oneshot_config_channel(reader->adc_handle, channel, &config_channel), cleanup, TAG,
                      "config channel");
    adc_cali_curve_fitting_config_t config_cali = {
        .unit_id = unit, .chan = channel, .atten = ADC_ATTEN, .bitwidth = ADC_BITWIDTH_DEFAULT};
    ESP_GOTO_ON_ERROR(adc_cali_create_scheme_curve_fitting(&config_cali, &reader->cali_handle), cleanup, TAG,
                      "config calibration");
    reader->channel = channel;
    return ESP_OK;

cleanup:
    (void)adc_oneshot_del_unit(reader->adc_handle);
    return ret;
}

esp_err_t adc_reader_read_mv(const adc_reader_t *reader, int *voltage_mv) {
    int32_t sum = 0;
    for (int32_t i = 0; i < ADC_SAMPLES; i++) {
        int raw = 0;
        ESP_RETURN_ON_ERROR(adc_oneshot_read(reader->adc_handle, reader->channel, &raw), TAG, "read");
        sum += raw;
    }
    const int32_t average = sum / ADC_SAMPLES;
    ESP_RETURN_ON_ERROR(adc_cali_raw_to_voltage(reader->cali_handle, average, voltage_mv), TAG, "to mv");
    return ESP_OK;
}
