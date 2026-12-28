#include "map_service.h"
#include "https_slot.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>
#include <atomic>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "mbedtls/sha256.h"
#include "map_request_limit.h"
#include "map_service_heartbeat.h"

namespace {
constexpr size_t MAX_JSON = 65536;
constexpr size_t MAX_TILE = 512 * 1024;
struct Request { double latitude, longitude; char cell[20]; };
struct Tile { char cell[20], url[1024], sha[65]; size_t size; };
QueueHandle_t requests = nullptr;
KoRoFoSettings config = {};
unsigned revision = 0;
std::atomic<bool> stop_requested{false}, worker_stopped{true};
portMUX_TYPE position_lock = portMUX_INITIALIZER_UNLOCKED;
Request last_position = {};
bool position_available = false;

bool latest_position(Request &position)
{
    portENTER_CRITICAL(&position_lock);
    bool available = position_available;
    if (available) position = last_position;
    portEXIT_CRITICAL(&position_lock);
    return available;
}

uint32_t milliseconds() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); }

bool valid_cell(const char *s)
{
    if (!s || strlen(s) != 15 || s[0] != '8') return false;
    for (; *s; s++) if (!((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'f'))) return false;
    return true;
}

bool tile_reference(const cJSON *item, Tile &tile)
{
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(item, "h3_index");
    const cJSON *url = cJSON_GetObjectItemCaseSensitive(item, "tile_url");
    const cJSON *sha = cJSON_GetObjectItemCaseSensitive(item, "sha256");
    const cJSON *size = cJSON_GetObjectItemCaseSensitive(item, "size_bytes");
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(item, "ready")) ||
        !cJSON_IsString(id) || !valid_cell(id->valuestring) ||
        !cJSON_IsString(url) || !url->valuestring || strncmp(url->valuestring, "https://", 8) ||
        strlen(url->valuestring) >= sizeof(tile.url) || !cJSON_IsString(sha) ||
        !sha->valuestring || strlen(sha->valuestring) != 64 || !cJSON_IsNumber(size) ||
        size->valuedouble < 1 || size->valuedouble > MAX_TILE) return false;
    snprintf(tile.cell, sizeof(tile.cell), "%s", id->valuestring);
    snprintf(tile.url, sizeof(tile.url), "%s", url->valuestring);
    snprintf(tile.sha, sizeof(tile.sha), "%s", sha->valuestring);
    tile.size = static_cast<size_t>(size->valuedouble);
    return true;
}

esp_http_client_handle_t http_open(const char *url, int &status, int timeout_ms = 30000)
{
    if (!https_slot_take()) return nullptr;
    esp_http_client_config_t options = {};
    options.url = url;
    options.timeout_ms = timeout_ms;
    options.buffer_size = 4096;
    options.crt_bundle_attach = esp_crt_bundle_attach;
    auto client = esp_http_client_init(&options);
    if (!client) { https_slot_give(); return nullptr; }
    esp_err_t error = esp_http_client_open(client, 0);
    if (error != ESP_OK) {
        printf("KoRoFo HTTPS open failed: %s. Internal free %u, largest %u; PSRAM free %u, largest %u.\n",
               esp_err_to_name(error),
               static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
               static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
               static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)),
               static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
        esp_http_client_cleanup(client); https_slot_give(); return nullptr;
    }
    int64_t headers = esp_http_client_fetch_headers(client);
    if (headers < 0) {
        printf("KoRoFo HTTPS headers failed: %lld. DMA free %u, largest %u.\n",
               static_cast<long long>(headers),
               static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)),
               static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)));
        esp_http_client_cleanup(client);
        https_slot_give();
        return nullptr;
    }
    status = esp_http_client_get_status_code(client);
    return client;
}

void http_close(esp_http_client_handle_t client)
{
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    https_slot_give();
}

bool digest_matches(FILE *file, const Tile &tile)
{
    mbedtls_sha256_context ctx;
    mbedtls_sha256_init(&ctx);
    bool ok = mbedtls_sha256_starts(&ctx, 0) == 0;
    uint8_t buffer[2048], digest[32];
    size_t total = 0, count;
    while (ok && (count = fread(buffer, 1, sizeof(buffer), file)) > 0) {
        total += count;
        ok = total <= tile.size && mbedtls_sha256_update(&ctx, buffer, count) == 0;
    }
    ok = ok && !ferror(file) && total == tile.size && mbedtls_sha256_finish(&ctx, digest) == 0;
    mbedtls_sha256_free(&ctx);
    if (!ok) return false;
    char hex[65];
    for (size_t i = 0; i < 32; i++) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    return strcmp(hex, tile.sha) == 0;
}

bool ensure_tile(const Tile &tile)
{
    char path[128], temporary[136], directory[64];
    map_tile_path(tile.cell, path, sizeof(path));
    FILE *existing = fopen(path, "rb");
    if (existing) {
        bool valid = digest_matches(existing, tile);
        fclose(existing);
        if (valid) return true;
    }
    mkdir("/sdcard/MAPS", 0775);
    mkdir("/sdcard/MAPS/TILES", 0775);
    snprintf(directory, sizeof(directory), "/sdcard/MAPS/TILES/%.6s", tile.cell);
    mkdir(directory, 0775);
    snprintf(temporary, sizeof(temporary), "%s.tmp", path);
    // Open the file before starting TLS so directory reads have more internal RAM.
    FILE *file = fopen(temporary, "wb");
    if (!file) {
        int error = errno;
        printf("KoRoFo tile %s cannot open TF file: errno %d, DMA free %u, largest %u.\n",
               tile.cell, error, static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)),
               static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)));
        return false;
    }
    int status = 0;
    auto client = http_open(tile.url, status);
    if (!client || status != 200) {
        printf("KoRoFo tile %s download failed: HTTP %d.\n", tile.cell, status);
        if (client) http_close(client);
        fclose(file);
        unlink(temporary);
        return false;
    }
    size_t total = 0;
    bool ok = true;
    char buffer[2048];
    while (true) {
        int count = esp_http_client_read(client, buffer, sizeof(buffer));
        if (count < 0) {
            printf("KoRoFo tile %s HTTPS read failed (%d) after %u/%u bytes. DMA free %u, largest %u.\n",
                   tile.cell, count, static_cast<unsigned>(total), static_cast<unsigned>(tile.size),
                   static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)),
                   static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)));
            ok = false; break;
        }
        if (!count) break;
        total += count;
        if (total > tile.size || fwrite(buffer, 1, count, file) != static_cast<size_t>(count)) { ok = false; break; }
    }
    if (fclose(file) != 0) ok = false;
    http_close(client);
    file = fopen(temporary, "rb");
    ok = ok && file && digest_matches(file, tile);
    if (file) fclose(file);
    if (ok) {
        unlink(path);
        ok = rename(temporary, path) == 0;
    }
    if (!ok) {
        printf("KoRoFo tile %s failed verification or save (%u/%u bytes, errno %d).\n", tile.cell,
               static_cast<unsigned>(total), static_cast<unsigned>(tile.size), errno);
        unlink(temporary);
    }
    else {
        __atomic_add_fetch(&revision, 1, __ATOMIC_RELAXED);
        printf("KoRoFo saved tile %s (%u bytes).\n", tile.cell, static_cast<unsigned>(tile.size));
    }
    return ok;
}

void service_task(void *)
{
    char *body = static_cast<char *>(heap_caps_malloc(MAX_JSON + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!body) { puts("KoRoFo map service: no JSON buffer."); worker_stopped = true; vTaskDelete(nullptr); return; }
    MapRequestLimit limit;
    MapServiceHeartbeat heartbeat;
    Request active = {};
    bool pending = false;
    TickType_t retry_at = 0;
    while (!stop_requested) {
        Request incoming = {};
        if (xQueueReceive(requests, &incoming, 0) == pdTRUE) {
            active = incoming; pending = true; retry_at = 0;
        }
        TickType_t now = xTaskGetTickCount();
        uint32_t now_ms = milliseconds();
        Request position = {};
        bool have_position = latest_position(position);
        bool normal_request = pending && (!retry_at || static_cast<int32_t>(now - retry_at) >= 0);
        bool heartbeat_request = have_position && heartbeat.due(now_ms);
        if ((!normal_request && !heartbeat_request) || !limit.can_request(now_ms)) {
            vTaskDelay(pdMS_TO_TICKS(250)); continue;
        }
        bool heartbeat_only = !normal_request;
        if (heartbeat_request && !hardware_wifi_connected()) {
            hardware_request_wifi_reconnect();
            // Give an in-progress reconnect a short chance to acquire an IP.
            int64_t deadline = esp_timer_get_time() + 8000000;
            while (!stop_requested && !hardware_wifi_connected() && esp_timer_get_time() < deadline)
                vTaskDelay(pdMS_TO_TICKS(250));
            if (stop_requested) break;
            have_position = latest_position(position);
        }
        Request query = heartbeat_only ? position : active;
        if (have_position && strcmp(query.cell, position.cell) == 0) query = position;
        now_ms = milliseconds();
        limit.record_request(now_ms);
        heartbeat.record_request(now_ms);
        char url[384];
        size_t length = strlen(config.maps_url);
        while (length && config.maps_url[length-1] == '/') length--;
        snprintf(url, sizeof(url), "%.*s/map?lat=%.10f&lng=%.10f",
                 static_cast<int>(length), config.maps_url, query.latitude, query.longitude);
        int status = 0;
        auto client = http_open(url, status, heartbeat_only ? 20000 : 30000);
        size_t used = 0;
        bool ok = client && (status == 200 || status == 202 || status == 503);
        if (ok) {
            while (used < MAX_JSON) {
                int count = esp_http_client_read(client, body + used, MAX_JSON - used);
                if (count < 0) { ok = false; break; }
                if (!count) break;
                used += count;
            }
            if (used == MAX_JSON) ok = false;
        }
        if (client) http_close(client);
        body[used] = 0;
        if (heartbeat_request) {
            printf("KoRoFo map heartbeat: cell %s, Wi-Fi %s, HTTP %d.\n",
                   query.cell, hardware_wifi_connected() ? "connected" : "disconnected", status);
        }
        if (heartbeat_only) {
            // A ready response can also finish a pending tile. Other heartbeat
            // responses leave the normal retry schedule unchanged.
            if (!pending || strcmp(query.cell, active.cell) || status != 200) continue;
        }
        cJSON *payload = ok ? cJSON_Parse(body) : nullptr;
        const cJSON *requested = cJSON_GetObjectItemCaseSensitive(payload, "requested_cell");
        const cJSON *id = cJSON_GetObjectItemCaseSensitive(requested, "h3_index");
        const cJSON *retry = cJSON_GetObjectItemCaseSensitive(payload, "retry_after_seconds");
        unsigned delay = status == 202 ? 5 : 60;
        if (status == 503 && cJSON_IsNumber(retry) && retry->valuedouble > 0 && retry->valuedouble < 86400)
            delay = static_cast<unsigned>(retry->valuedouble);
        bool ready = false;
        Tile current = {};
        if (status == 200 && cJSON_IsString(id) && id->valuestring &&
            strcmp(id->valuestring, active.cell) == 0 && tile_reference(requested, current)) {
            ready = ensure_tile(current);
            if (!ready) delay = 10;
        }
        if (ready) {
            pending = false;
            printf("KoRoFo cell %s ready.\n", active.cell);
            const cJSON *cells = cJSON_GetObjectItemCaseSensitive(payload, "cells");
            const cJSON *item = nullptr;
            cJSON_ArrayForEach(item, cells) {
                if (stop_requested) break;
                Request newer;
                if (xQueuePeek(requests, &newer, 0) == pdTRUE) break;
                if (heartbeat.due(milliseconds())) {
                    // Finish the remaining neighbors after the next map request.
                    pending = true;
                    retry_at = 0;
                    break;
                }
                Tile neighbor = {};
                if (tile_reference(item, neighbor) && strcmp(neighbor.cell, active.cell) != 0) ensure_tile(neighbor);
            }
        } else {
            if (status == 200) printf("KoRoFo cell %s: HTTP 200, local tile unavailable, retry in %u s.\n", active.cell, delay);
            else printf("KoRoFo cell %s: HTTP %d, retry in %u s.\n", active.cell, status, delay);
            retry_at = xTaskGetTickCount() + pdMS_TO_TICKS(delay * 1000);
        }
        cJSON_Delete(payload);
    }
    heap_caps_free(body);
    worker_stopped = true;
    vTaskDelete(nullptr);
}
}

void map_tile_path(const char *cell, char *path, size_t capacity)
{
    if (!valid_cell(cell)) { if (capacity) path[0] = 0; return; }
    snprintf(path, capacity, "/sdcard/MAPS/TILES/%.6s/%s.h3d.zlib", cell, cell + 6);
}

bool map_service_start(const KoRoFoSettings &settings)
{
    if (!settings.maps_url[0] || !settings.ssid[0]) return false;
    config = settings;
    requests = xQueueCreate(1, sizeof(Request));
    if (!requests) return false;
    stop_requested = false;
    worker_stopped = false;
    if (xTaskCreate(service_task, "korofo_maps", 12288, nullptr, 3, nullptr) == pdPASS) return true;
    worker_stopped = true;
    return false;
}

void map_service_stop()
{
    stop_requested = true;
    while (!worker_stopped) vTaskDelay(pdMS_TO_TICKS(100));
}

void map_service_request(double latitude, double longitude, const char *cell)
{
    if (!requests || !valid_cell(cell)) return;
    Request request = {latitude, longitude, {}};
    snprintf(request.cell, sizeof(request.cell), "%s", cell);
    xQueueOverwrite(requests, &request);
}

void map_service_update_position(double latitude, double longitude, const char *cell)
{
    if (!requests || !valid_cell(cell)) return;
    portENTER_CRITICAL(&position_lock);
    last_position.latitude = latitude;
    last_position.longitude = longitude;
    snprintf(last_position.cell, sizeof(last_position.cell), "%s", cell);
    position_available = true;
    portEXIT_CRITICAL(&position_lock);
}

unsigned map_service_revision() { return __atomic_load_n(&revision, __ATOMIC_RELAXED); }
