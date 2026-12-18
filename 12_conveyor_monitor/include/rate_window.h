#pragma once

#include <stdint.h>

#define RATE_WINDOW_PERIODS UINT32_C(60)
#define RATE_WINDOW_SLOTS (RATE_WINDOW_PERIODS + 1)  // N intervals need N + 1 readings

typedef struct {
    uint32_t totals[RATE_WINDOW_SLOTS];
    uint32_t next;
    uint32_t filled;
} rate_window_t;

void rate_window_init(rate_window_t *window);

/**
 * @brief Call once per period.
 * @param total Monotonic counter; uint32_t overflow is allowed.
 * @return Parts per minute; extrapolated until the window fills.
 */
uint32_t rate_window_push(rate_window_t *window, uint32_t total);
