#pragma once

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#define REPORT_LEN ((size_t)96)
#define REPORT_MUTEX_TIMEOUT_MS UINT32_C(100)

typedef enum {
    REPORT_OK,
    REPORT_BUSY,              ///< mutex not taken within REPORT_MUTEX_TIMEOUT_MS
    REPORT_HALTED,            ///< write rejected after halt
    REPORT_ALREADY_APPENDED,  ///< also returned before the first line
} report_status_t;

typedef struct {
    char text[REPORT_LEN];
    bool appended;
    const atomic_bool *halted;  ///< owned elsewhere, read under the mutex
    SemaphoreHandle_t mutex;
    StaticSemaphore_t mutex_storage;
} report_t;

/** @brief Must not be copied afterwards: the mutex lives inside. */
void report_init(report_t *report, const atomic_bool *halted);

/** @brief Allows one append. @return OK, BUSY or HALTED. */
report_status_t report_write_line(report_t *report, const char *line);

/** @return OK, BUSY, HALTED or ALREADY_APPENDED. */
report_status_t report_append(report_t *report, const char *text);

/** @brief Ignores the halted flag; retry on BUSY. @return OK or BUSY. */
report_status_t report_write_halted(report_t *report, const char *text);

/** @brief Truncates to out_size, always NUL-terminated. @return OK or BUSY. */
report_status_t report_copy(report_t *report, char *out, size_t out_size);
