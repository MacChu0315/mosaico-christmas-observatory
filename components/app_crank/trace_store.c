// SPDX-License-Identifier: Apache-2.0
#include "trace_store.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include "esp_iris.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs.h"

enum { KEEP = 8, TRACE_METHOD = 6 };
static const char *TAG = "obs_trace";
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static QueueHandle_t queue;
static trace_record_t records[KEEP];
static uint32_t newest, failures;
static uint64_t boot;
static uint32_t reset_reason;

static void key_name(char *key, unsigned slot)
{
    snprintf(key, 12, "row%u", slot);
}

static esp_err_t load_records(void)
{
    nvs_handle_t nvs;
    esp_err_t err = nvs_open("obs_trace_v1", NVS_READONLY, &nvs);
    if (err != ESP_OK) {
        return err == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : err;
    }
    for (unsigned i = 0; i < KEEP; ++i) {
        char key[12];
        key_name(key, i);
        size_t len = sizeof(records[i]);
        err = nvs_get_blob(nvs, key, &records[i], &len);
        if (err == ESP_ERR_NVS_NOT_FOUND) {
            continue;
        }
        if (err != ESP_OK || len != sizeof(records[i]) || records[i].seq % KEEP != i ||
                records[i].result > TRACE_LOST || records[i].fault[sizeof(records[i].fault) - 1]) {
            nvs_close(nvs);
            return err == ESP_OK ? ESP_ERR_INVALID_RESPONSE : err;
        }
        if (records[i].seq > newest) {
            newest = records[i].seq;
        }
    }
    nvs_close(nvs);
    return ESP_OK;
}

static esp_err_t save(const trace_record_t *record)
{
    char key[12];
    nvs_handle_t nvs;
    key_name(key, record->seq % KEEP);
    esp_err_t err = nvs_open("obs_trace_v1", NVS_READWRITE, &nvs);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_blob(nvs, key, record, sizeof(*record));
    if (err == ESP_OK) {
        err = nvs_commit(nvs);
    }
    nvs_close(nvs);
    return err;
}

static void writer(void *ctx)
{
    (void)ctx;
    static trace_record_t row;
    for (;;) {
        if (xQueueReceive(queue, &row, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        esp_err_t err = save(&row);
        portENTER_CRITICAL(&lock);
        newest = row.seq;
        records[row.seq % KEEP] = row;
        failures += err != ESP_OK;
        portEXIT_CRITICAL(&lock);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Record only in RAM: %s", esp_err_to_name(err));
        }
        ESP_LOGI(TAG, "seq=%" PRIu32 " round=%" PRIu32 " %s start=%" PRId64 " stop=%" PRId64
                 " unpowered=%" PRIu64 " pre=%d launch=%d lag=%" PRId32 " end=%d post=%d",
                 row.seq, row.round, round_trace_result(row.result), row.start, row.stop, row.free_counts,
                 row.before_mv, row.launch_pwm, row.delay_ms, row.end_mv, row.after_mv);
    }
}

void trace_store_submit(const trace_record_t *record)
{
    if (queue && xQueueSend(queue, record, 0) != pdTRUE) {
        portENTER_CRITICAL(&lock);
        ++failures;
        portEXIT_CRITICAL(&lock);
        ESP_LOGE(TAG, "Trace queue full: seq=%" PRIu32, record->seq);
    }
}

static esp_err_t read_record(const esp_iris_rpc_request_t *req, uint8_t *response,
                             size_t capacity, size_t *size, void *ctx)
{
    (void)ctx;
    if (req->payload_size > 1 || !capacity) {
        return ESP_ERR_INVALID_SIZE;
    }
    const unsigned offset = req->payload_size ? req->payload[0] : 0;
    if (offset >= KEEP) {
        return ESP_ERR_INVALID_ARG;
    }
    trace_record_t *r = malloc(sizeof(*r));
    if (!r) {
        return ESP_ERR_NO_MEM;
    }
    portENTER_CRITICAL(&lock);
    const uint32_t last = newest;
    const uint32_t errors = failures;
    *r = records[(last - offset) % KEEP];
    portEXIT_CRITICAL(&lock);
    int n = snprintf((char *)response, capacity,
                     "{\"boot\":\"%" PRIu64 "\",\"reset\":%" PRIu32 ",\"newest\":%" PRIu32
                     ",\"errors\":%" PRIu32 ",\"per_turn\":%d,\"row\":",
                     boot, reset_reason, last, errors, TRACE_COUNTS_PER_TURN);
    if (n < 0 || (size_t)n >= capacity) {
        free(r);
        return ESP_ERR_INVALID_SIZE;
    }
    const size_t used = (size_t)n;
    char *out = (char *)response + used;
    const size_t remaining = capacity - used;
    if (last <= offset || r->seq != last - offset) {
        n = snprintf(out, remaining, "null}");
    } else {
        n = snprintf(out, remaining,
                     "{\"seq\":%" PRIu32 ",\"boot\":\"%" PRIu64 "\",\"reset\":%" PRIu32
                     ",\"round\":%" PRIu32 ",\"encounter\":%u,\"slot\":%u,\"direction\":%d,"
                     "\"result\":\"%s\",\"fault\":\"%s\",\"free_counts\":%" PRIu64 ",\"powered_counts\":%" PRIu64
                     ",\"gaps\":%u,\"start_ms\":%" PRIu32 ",\"start\":%" PRId64 ",\"target\":%" PRId64
                     ",\"stop\":%" PRId64 ",\"delay_ms\":%" PRId32 ",\"elapsed_ms\":%" PRId32
                     ",\"before_mv\":%d,\"min_mv\":%d,\"max_mv\":%d,\"end_mv\":%d,\"after_mv\":%d,"
                     "\"after_ms\":%" PRId32 ",\"launch_pwm\":%d,\"peak_pwm\":%d,\"starts\":%u,\"probes\":%u}}",
                     r->seq, r->boot, r->reset, r->round, r->encounter, r->slot, r->sign,
                     round_trace_result(r->result), r->fault, r->free_counts, r->powered_counts,
                     r->gaps, r->start_ms, r->start, r->target, r->stop, r->delay_ms, r->elapsed_ms,
                     (int)r->before_mv, (int)r->min_mv, (int)r->max_mv, (int)r->end_mv, (int)r->after_mv,
                     r->after_ms, r->launch_pwm, r->peak_pwm, r->starts, r->probes);
    }
    free(r);
    if (n < 0 || (size_t)n >= remaining) {
        return ESP_ERR_INVALID_SIZE;
    }
    *size = used + (size_t)n;
    return ESP_OK;
}

esp_err_t trace_store_start(round_trace_t *trace, uint16_t service_id)
{
    static esp_iris_status_t status;
    esp_err_t err = esp_iris_get_status(&status);
    if (err != ESP_OK) {
        return err;
    }
    boot = status.boot_id;
    reset_reason = status.reset_reason;
    err = load_records();
    if (err != ESP_OK) {
        return err;
    }
    round_trace_init(trace, boot, reset_reason, newest);
    queue = xQueueCreate(4, sizeof(trace_record_t));
    if (!queue) {
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(writer, "trace_store", 4096, NULL, 2, NULL) != pdPASS) {
        vQueueDelete(queue);
        queue = NULL;
        return ESP_ERR_NO_MEM;
    }
    return esp_iris_rpc_register(service_id, TRACE_METHOD, read_record, NULL);
}
