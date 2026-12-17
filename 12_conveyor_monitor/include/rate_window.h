#pragma once

#include <stdint.h>

#define RATE_WINDOW_PERIODS UINT32_C(60)
#define RATE_WINDOW_SLOTS (RATE_WINDOW_PERIODS + 1)

/** @brief Ring of the last RATE_WINDOW_SLOTS counter readings. */
typedef struct {
    uint32_t totals[RATE_WINDOW_SLOTS];
    uint32_t next;    ///< slot for the next reading
    uint32_t filled;  ///< readings stored, up to RATE_WINDOW_SLOTS
} rate_window_t;

/** @brief Clears the window. */
void rate_window_init(rate_window_t *window);

/**
 * @brief Stores a counter reading taken once per period.
 *
 * @param total Monotonic part counter; uint32_t overflow is allowed.
 * @return Parts per minute over the last RATE_WINDOW_PERIODS periods.
 *         Until the window fills, the rate is extrapolated from the periods so far.
 */
uint32_t rate_window_push(rate_window_t *window, uint32_t total);
