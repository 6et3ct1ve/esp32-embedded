#pragma once

#include <stdint.h>

#define SAMPLE_LOG_CAPACITY UINT32_C(360)  // one hour at a 10 s period

/** @brief A zeroed struct is a valid empty log: RTC_DATA_ATTR is ready after a cold boot. */
typedef struct {
    uint16_t samples_mv[SAMPLE_LOG_CAPACITY];
    uint32_t next;
    uint32_t filled;
} sample_log_t;

void sample_log_clear(sample_log_t *sample_log);

/** @brief Overwrites the oldest sample when full. */
void sample_log_push(sample_log_t *sample_log, uint16_t voltage_mv);

uint32_t sample_log_count(const sample_log_t *sample_log);

/**
 * @param position 0 is the oldest sample.
 * @pre position < sample_log_count(sample_log)
 */
uint16_t sample_log_at(const sample_log_t *sample_log, uint32_t position);
