// SPDX-License-Identifier: Apache-2.0
#include "discovery_store.h"
#include "discovery_data.h"

#include <errno.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_heap_caps.h"
#include "esp_iris.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "mosaico_nand_storage.h"

#define STORE_DIR "/nand/observatory"
#define CHUNK_BYTES (32 * 1024)
static const char *TAG = "obs_store";
static SemaphoreHandle_t cache_lock;
static uint8_t *cache;
static atomic_int wanted = APP_OBSERVATION_ENCOUNTER_ASTEROID;
static atomic_int loaded = -1;
static atomic_uint verified;
static atomic_uint served;
static atomic_bool finished;

const uint8_t *discovery_store_acquire(app_observation_encounter_t id)
{
    atomic_store(&wanted, (int)id);
    if (cache_lock && xSemaphoreTake(cache_lock, 0) == pdTRUE) {
        if (loaded == (int)id) {
            ++served;
            return cache;
        }
        xSemaphoreGive(cache_lock);
    }
    return NULL;
}

void discovery_store_release(void)
{
    xSemaphoreGive(cache_lock);
}

static esp_err_t status_rpc(const esp_iris_rpc_request_t *request, uint8_t *out,
                            size_t capacity, size_t *size, void *ctx)
{
    (void)ctx;
    if (request->payload_size) {
        return ESP_ERR_INVALID_ARG;
    }
    const int n = snprintf((char *)out, capacity,
                           "{\"version\":7,\"finished\":%s,\"verified\":%u,\"loaded\":%d,\"served\":%u}",
                           finished ? "true" : "false", (unsigned)verified, (int)loaded, (unsigned)served);
    if (n < 0 || (size_t)n >= capacity) {
        return ESP_ERR_INVALID_SIZE;
    }
    *size = n;
    return ESP_OK;
}

/* Load into the private cache only while the worker owns the lock. Compare
 * against the installation copy before exposing compressed data to the UI. */
static bool read_pack(const char *path, const discovery_data_t *item)
{
    struct stat st;
    if (stat(path, &st) || st.st_size != item->bytes) {
        return false;
    }
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        return false;
    }
    size_t offset = 0;
    while (offset < item->bytes) {
        size_t length = item->bytes - offset;
        if (length > CHUNK_BYTES) {
            length = CHUNK_BYTES;
        }
        const ssize_t n = read(fd, cache + offset, length);
        if (n <= 0) {
            break;
        }
        offset += n;
    }
    return close(fd) == 0 && offset == item->bytes && memcmp(cache, item->data, offset) == 0;
}

static bool install_pack(const char *path, const discovery_data_t *item)
{
    char temp[96];
    const int len = snprintf(temp, sizeof(temp), "%s.part", path);
    if (len < 0 || (size_t)len >= sizeof(temp)) {
        return false;
    }
    /* Only this content-addressed staging file can be retried after power loss. */
    int fd = open(temp, O_CREAT | O_TRUNC | O_WRONLY, 0600);
    if (fd < 0) {
        return false;
    }
    size_t offset = 0;
    while (offset < item->bytes) {
        const size_t left = item->bytes - offset;
        ssize_t n = write(fd, item->data + offset, left < CHUNK_BYTES ? left : CHUNK_BYTES);
        if (n <= 0) {
            break;
        }
        offset += n;
    }
    const bool synced = offset == item->bytes && fsync(fd) == 0;
    if (close(fd) == 0 && synced && read_pack(temp, item) && rename(temp, path) == 0) {
        return true;
    }
    if (unlink(temp) != 0 && errno != ENOENT) {
        ESP_LOGW(TAG, "Could not remove staging file for %s", item->name);
    }
    return false;
}

static bool cache_pack(int id, bool install)
{
    const discovery_data_t *item = &discovery_data[id];
    char path[80];
    const int n = snprintf(path, sizeof(path), STORE_DIR "/v7-%s.bin", item->digest);
    if (n < 0 || (size_t)n >= sizeof(path)) {
        return false;
    }
    xSemaphoreTake(cache_lock, portMAX_DELAY);
    loaded = -1;
    const bool ok = read_pack(path, item) || (install && install_pack(path, item));
    if (ok) {
        loaded = id;
    }
    xSemaphoreGive(cache_lock);
    if (!ok) {
        ESP_LOGW(TAG, "Using firmware copy of %s", item->name);
    }
    return ok;
}

static void load_assets(void *ctx)
{
    (void)ctx;
    const esp_err_t err = mosaico_nand_storage_mount(NULL);
    if (err != ESP_OK || (mkdir(STORE_DIR, 0755) != 0 && errno != EEXIST)) {
        ESP_LOGE(TAG, "NAND unavailable (%s, errno=%d), using firmware assets", esp_err_to_name(err), errno);
        finished = true;
        vTaskDelete(NULL);
        return;
    }
    for (int i = 0; i < APP_OBSERVATION_ENCOUNTER_COUNT; ++i) {
        if (cache_pack(i, true)) {
            ++verified;
        }
    }
    finished = true;
    ESP_LOGI(TAG, "Verified %u discovery packs", (unsigned)verified);
    int previous = loaded;
    for (;;) {
        const int requested = wanted;
        if (requested != previous) {
            cache_pack(requested, false);
            previous = requested;
        }
        vTaskDelay(pdMS_TO_TICKS(40));
    }
}

esp_err_t discovery_store_start(void)
{
    if (cache_lock) {
        return ESP_ERR_INVALID_STATE;
    }
    size_t largest = 0;
    for (int i = 0; i < APP_OBSERVATION_ENCOUNTER_COUNT; ++i) {
        if (discovery_data[i].bytes > largest) {
            largest = discovery_data[i].bytes;
        }
    }
    cache = heap_caps_malloc(largest, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!cache) {
        return ESP_ERR_NO_MEM;
    }
    cache_lock = xSemaphoreCreateMutex();
    if (!cache_lock || xTaskCreate(load_assets, "obs_assets", 8192, NULL, 2, NULL) != pdPASS) {
        if (cache_lock) {
            vSemaphoreDelete(cache_lock);
            cache_lock = NULL;
        }
        heap_caps_free(cache);
        cache = NULL;
        return ESP_ERR_NO_MEM;
    }
    return esp_iris_rpc_register(0x4f42, 2, status_rpc, NULL);
}
