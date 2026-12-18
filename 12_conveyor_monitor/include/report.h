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
    REPORT_HALTED,            ///< system halted, write rejected
    REPORT_ALREADY_APPENDED,  ///< current line already has its addition
} report_status_t;

/** @brief Shared report line, guarded by its own mutex. */
typedef struct {
    char text[REPORT_LEN];
    bool appended;              ///< ADC already added to the current line
    const atomic_bool *halted;  ///< owned elsewhere, read under the mutex
    SemaphoreHandle_t mutex;
    StaticSemaphore_t mutex_storage;
} report_t;

/** @brief Creates the mutex in place; the report must not be copied afterwards. */
void report_init(report_t *report, const atomic_bool *halted);

/** @brief Replaces the line and allows one append. @return OK, BUSY or HALTED. */
report_status_t report_write_line(report_t *report, const char *line);

/** @brief Appends to the current line once. @return OK, BUSY, HALTED or ALREADY_APPENDED. */
report_status_t report_append(report_t *report, const char *text);

/** @brief Replaces the line ignoring the halted flag; the caller retries on BUSY. @return OK or BUSY. */
report_status_t report_write_halted(report_t *report, const char *text);

/** @brief Copies the line into out, truncated to out_size. @return OK or BUSY. */
report_status_t report_copy(report_t *report, char *out, size_t out_size);
