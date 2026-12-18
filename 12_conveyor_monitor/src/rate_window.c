#include "rate_window.h"

#include <stdint.h>

#define MIN_READINGS UINT32_C(2)  // one interval needs two readings

void rate_window_init(rate_window_t *window) { *window = (rate_window_t){0}; }

uint32_t rate_window_push(rate_window_t *window, uint32_t total) {
    window->totals[window->next] = total;
    window->next = (window->next + 1) % RATE_WINDOW_SLOTS;
    if (window->filled < RATE_WINDOW_SLOTS) {
        window->filled++;
    }
    if (window->filled < MIN_READINGS) {
        return 0;
    }

    const uint32_t oldest_slot = (window->filled < RATE_WINDOW_SLOTS) ? 0 : window->next;
    const uint32_t delta = total - window->totals[oldest_slot];
    const uint32_t intervals = window->filled - 1;
    return delta * RATE_WINDOW_PERIODS / intervals;
}
