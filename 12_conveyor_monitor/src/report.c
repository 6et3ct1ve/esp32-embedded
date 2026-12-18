#include "report.h"

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

void report_init(report_t *report, const atomic_bool *halted) {
    *report = (report_t){0};
    report->halted = halted;
    report->appended = true;  // no line yet: nothing to append to
    report->mutex = xSemaphoreCreateMutexStatic(&report->mutex_storage);
}

static void copy_truncated(char *dst, size_t dst_size, const char *src) {
    if (dst_size == 0) {
        return;
    }
    const size_t len = strnlen(src, dst_size - 1);
    // NOLINTNEXTLINE(clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling
    memcpy(dst, src, len);
    dst[len] = '\0';
}

report_status_t report_write_line(report_t *report, const char *line) {
    if (xSemaphoreTake(report->mutex, pdMS_TO_TICKS(REPORT_MUTEX_TIMEOUT_MS)) != pdTRUE) {
        return REPORT_BUSY;
    }
    report_status_t status = REPORT_OK;
    if (atomic_load(report->halted)) {
        status = REPORT_HALTED;
    } else {
        copy_truncated(report->text, REPORT_LEN, line);
        report->appended = false;
    }
    (void)xSemaphoreGive(report->mutex);
    return status;
}

report_status_t report_append(report_t *report, const char *text) {
    if (xSemaphoreTake(report->mutex, pdMS_TO_TICKS(REPORT_MUTEX_TIMEOUT_MS)) != pdTRUE) {
        return REPORT_BUSY;
    }
    report_status_t status = REPORT_OK;
    if (atomic_load(report->halted)) {
        status = REPORT_HALTED;
    } else if (report->appended) {
        status = REPORT_ALREADY_APPENDED;
    } else {
        const size_t len = strnlen(report->text, REPORT_LEN);
        copy_truncated(report->text + len, REPORT_LEN - len, text);
        report->appended = true;
    }
    (void)xSemaphoreGive(report->mutex);
    return status;
}

report_status_t report_write_halted(report_t *report, const char *text) {
    if (xSemaphoreTake(report->mutex, pdMS_TO_TICKS(REPORT_MUTEX_TIMEOUT_MS)) != pdTRUE) {
        return REPORT_BUSY;
    }
    copy_truncated(report->text, REPORT_LEN, text);
    report->appended = true;
    (void)xSemaphoreGive(report->mutex);
    return REPORT_OK;
}

report_status_t report_copy(report_t *report, char *out, size_t out_size) {
    if (xSemaphoreTake(report->mutex, pdMS_TO_TICKS(REPORT_MUTEX_TIMEOUT_MS)) != pdTRUE) {
        return REPORT_BUSY;
    }
    copy_truncated(out, out_size, report->text);
    (void)xSemaphoreGive(report->mutex);
    return REPORT_OK;
}
