#include "sample_log.h"

#include <assert.h>
#include <stdint.h>

#define MIN_READINGS UINT16_C(2)  // one interval needs two readings

void sample_log_clear(sample_log_t *sample_log) { *sample_log = (sample_log_t){0}; }

void sample_log_push(sample_log_t *sample_log, uint16_t voltage_mv) {
    sample_log->samples_mv[sample_log->next] = voltage_mv;
    sample_log->next = (sample_log->next + 1) % SAMPLE_LOG_CAPACITY;
    if (sample_log->filled < SAMPLE_LOG_CAPACITY) {
        sample_log->filled++;
    }
}

uint32_t sample_log_count(const sample_log_t *sample_log) { return sample_log->filled; }

uint16_t sample_log_at(const sample_log_t *sample_log, uint32_t position) {
    assert(position < sample_log->filled);
    const uint32_t oldest_slot = (sample_log->filled < SAMPLE_LOG_CAPACITY) ? 0 : sample_log->next;
    const uint32_t current_slot = (oldest_slot + position) % SAMPLE_LOG_CAPACITY;
    return sample_log->samples_mv[current_slot];
}
