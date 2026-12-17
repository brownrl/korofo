#include "komoot_service.h"
#include "hardware.h"

#include <cstdio>
#include <cstring>
#include <cmath>
#include <ctime>

#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "mbedtls/base64.h"

namespace {
constexpr size_t MAX_BODY = 256 * 1024;
constexpr size_t MAX_GPX = 2 * 1024 * 1024;
enum class RequestKind { Page, Download };
struct Request { RequestKind kind; unsigned page; uint32_t id; KomootRoute route; };
QueueHandle_t requests = nullptr, results = nullptr, downloads = nullptr;
char login[192], password[192], username[192], token[256];

struct Body { char *data; size_t length, capacity; bool overflow; size_t limit; };

esp_err_t collect(esp_http_client_event_t *event)
{
    if (event->event_id != HTTP_EVENT_ON_DATA || event->data_len <= 0) return ESP_OK;
    auto *body = static_cast<Body *>(event->user_data);
    size_t needed = body->length + static_cast<size_t>(event->data_len) + 1;
    size_t limit = body->limit ? body->limit : MAX_BODY;
    if (needed > limit + 1) { body->overflow = true; return ESP_FAIL; }
    if (needed > body->capacity) {
        size_t capacity = body->capacity ? body->capacity : 4096;
        while (capacity < needed) capacity *= 2;
        if (capacity > limit + 1) capacity = limit + 1;
        auto *data = static_cast<char *>(heap_caps_realloc(body->data, capacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!data) return ESP_ERR_NO_MEM;
        body->data = data;
        body->capacity = capacity;
    }
    memcpy(body->data + body->length, event->data, event->data_len);
    body->length += event->data_len;
    body->data[body->length] = 0;
    return ESP_OK;
}

void encode_segment(const char *input, char *out, size_t capacity)
{
    const char hex[] = "0123456789ABCDEF";
    size_t i = 0;
    while (*input && i + 3 < capacity) {
        unsigned char c = static_cast<unsigned char>(*input++);
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') out[i++] = c;
        else { out[i++] = '%'; out[i++] = hex[c >> 4]; out[i++] = hex[c & 15]; }
    }
    out[i] = 0;
}

bool get(const char *url, const char *user, const char *secret, bool hal, Body &body, int &status, bool gpx = false)
{
    char credentials[450], authorization[620];
    int length = snprintf(credentials, sizeof(credentials), "%s:%s", user, secret);
    if (length < 0 || static_cast<size_t>(length) >= sizeof(credentials)) return false;
    size_t encoded = 0;
    memcpy(authorization, "Basic ", 6);
    int error = mbedtls_base64_encode(reinterpret_cast<unsigned char *>(authorization + 6),
        sizeof(authorization) - 7, &encoded, reinterpret_cast<const unsigned char *>(credentials), length);
    memset(credentials, 0, sizeof(credentials));
    if (error) return false;
    authorization[6 + encoded] = 0;
    esp_http_client_config_t config = {};
    config.url = url;
    config.timeout_ms = 25000;
    config.buffer_size = 4096;
    config.buffer_size_tx = 1024;
    config.event_handler = collect;
    config.user_data = &body;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.disable_auto_redirect = true;
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) { memset(authorization, 0, sizeof(authorization)); return false; }
    esp_http_client_set_header(client, "Authorization", authorization);
    esp_http_client_set_header(client, "Accept", gpx ? "application/gpx+xml" : hal ? "application/hal+json, application/json" : "application/json");
    esp_http_client_set_header(client, "User-Agent", "kompy/0.2.0 (+https://github.com/Tsadoq/kompy)");
    esp_err_t result = esp_http_client_perform(client);
    status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);
    memset(authorization, 0, sizeof(authorization));
    printf("KoRoFo Komoot request: %s, HTTP %d, %u bytes.\n", esp_err_to_name(result), status,
           static_cast<unsigned>(body.length));
    return result == ESP_OK && !body.overflow && body.data;
}

void release(Body &body)
{
    if (body.data) { memset(body.data, 0, body.length); heap_caps_free(body.data); }
    body = {};
}

bool copy_string(cJSON *value, char *out, size_t size)
{
    if (cJSON_IsString(value) && value->valuestring && *value->valuestring &&
        strlen(value->valuestring) < size) {
        snprintf(out, size, "%s", value->valuestring);
        return true;
    }
    if (cJSON_IsNumber(value)) {
        int n = snprintf(out, size, "%.0f", value->valuedouble);
        return n > 0 && static_cast<size_t>(n) < size;
    }
    return false;
}

bool authenticate(KomootPage &page)
{
    if (username[0] && token[0]) return true;
    char encoded[sizeof(login) * 3 + 1], url[sizeof(encoded) + 64];
    encode_segment(login, encoded, sizeof(encoded));
    snprintf(url, sizeof(url), "https://api.komoot.de/v006/account/email/%s/", encoded);
    Body body = {};
    int status = 0;
    bool ok = get(url, login, password, false, body, status);
    memset(url, 0, sizeof(url));
    memset(encoded, 0, sizeof(encoded));
    if (!ok || status != 200) {
        snprintf(page.error, sizeof(page.error), "%s", status == 401 || status == 403
            ? "Komoot rejected the login." : "Could not connect to Komoot.");
        release(body);
        return false;
    }
    cJSON *json = cJSON_ParseWithLength(body.data, body.length);
    ok = json && copy_string(cJSON_GetObjectItemCaseSensitive(json, "username"), username, sizeof(username)) &&
        copy_string(cJSON_GetObjectItemCaseSensitive(json, "password"), token, sizeof(token));
    cJSON_Delete(json);
    release(body);
    if (!ok) {
        memset(username, 0, sizeof(username)); memset(token, 0, sizeof(token));
        snprintf(page.error, sizeof(page.error), "Unexpected Komoot login response.");
    }
    return ok;
}

void fetch(KomootPage &page)
{
    if (!login[0] || !password[0]) {
        snprintf(page.error, sizeof(page.error), "Set KOMOOT_LOGIN and KOMOOT_PASSWORD on the TF card.");
        return;
    }
    if (!hardware_status().wifi_connected) {
        snprintf(page.error, sizeof(page.error), "Wi-Fi is not connected.");
        return;
    }
    if (time(nullptr) < 1735689600) {
        snprintf(page.error, sizeof(page.error), "Waiting for a valid device clock.");
        return;
    }
    if (!authenticate(page)) return;
    char encoded[sizeof(username) * 3 + 1], url[sizeof(encoded) + 160];
    encode_segment(username, encoded, sizeof(encoded));
    snprintf(url, sizeof(url), "https://api.komoot.de/v007/users/%s/tours/?limit=%u&type=tour_planned&sort_field=date&sort_direction=desc&page=%u",
             encoded, KOMOOT_PAGE_SIZE, page.page);
    Body body = {};
    int status = 0;
    bool ok = get(url, username, token, true, body, status);
    if (!ok || status != 200) {
        if (status == 401 || status == 403) {
            memset(username, 0, sizeof(username)); memset(token, 0, sizeof(token));
        }
        if (body.overflow) snprintf(page.error, sizeof(page.error), "Komoot response exceeded the size limit.");
        else if (!status) snprintf(page.error, sizeof(page.error), "Could not connect to Komoot.");
        else snprintf(page.error, sizeof(page.error), "Komoot request failed (HTTP %d).", status);
        release(body);
        return;
    }
    cJSON *json = cJSON_ParseWithLength(body.data, body.length);
    if (!json || !cJSON_IsObject(json)) {
        snprintf(page.error, sizeof(page.error), "Unexpected Komoot route response.");
        cJSON_Delete(json); release(body); return;
    }
    cJSON *embedded = cJSON_GetObjectItemCaseSensitive(json, "_embedded");
    cJSON *routes = embedded ? cJSON_GetObjectItemCaseSensitive(embedded, "tours") : nullptr;
    if (routes && !cJSON_IsArray(routes)) {
        snprintf(page.error, sizeof(page.error), "Unexpected Komoot route response.");
    } else {
        cJSON *tour = nullptr;
        cJSON_ArrayForEach(tour, routes) {
            if (page.count >= KOMOOT_PAGE_SIZE) break;
            if (!cJSON_IsObject(tour)) continue;
            KomootRoute &route = page.routes[page.count];
            if (!copy_string(cJSON_GetObjectItemCaseSensitive(tour, "id"), route.id, sizeof(route.id)) ||
                strspn(route.id, "0123456789") != strlen(route.id)) continue;
            ++page.count;
            cJSON *name = cJSON_GetObjectItemCaseSensitive(tour, "name");
            snprintf(route.name, sizeof(route.name), "%s", cJSON_IsString(name) && name->valuestring && *name->valuestring
                ? name->valuestring : "Untitled route");
            cJSON *distance = cJSON_GetObjectItemCaseSensitive(tour, "distance");
            cJSON *elevation = cJSON_GetObjectItemCaseSensitive(tour, "elevation_up");
            if (cJSON_IsNumber(distance) && std::isfinite(distance->valuedouble) && distance->valuedouble >= 0) {
                route.has_distance = true; route.distance_km = distance->valuedouble / 1000;
            }
            if (cJSON_IsNumber(elevation) && std::isfinite(elevation->valuedouble) && elevation->valuedouble >= 0) {
                route.has_elevation = true; route.elevation_m = elevation->valuedouble;
            }
        }
        cJSON *pagination = cJSON_GetObjectItemCaseSensitive(json, "page");
        cJSON *total = pagination ? cJSON_GetObjectItemCaseSensitive(pagination, "totalPages") : nullptr;
        cJSON *links = cJSON_GetObjectItemCaseSensitive(json, "_links");
        if (cJSON_IsNumber(total)) page.has_next = page.page + 1 < total->valuedouble;
        else if (links) page.has_next = cJSON_GetObjectItemCaseSensitive(links, "next") != nullptr;
        else page.has_next = page.count == KOMOOT_PAGE_SIZE;
    }
    cJSON_Delete(json);
    release(body);
}

void fetch_gpx(KomootDownload &download)
{
    if (!login[0] || !password[0]) {
        snprintf(download.error, sizeof(download.error), "Set Komoot credentials on the TF card."); return;
    }
    if (!hardware_status().wifi_connected) {
        snprintf(download.error, sizeof(download.error), "Wi-Fi is not connected."); return;
    }
    if (time(nullptr) < 1735689600) {
        snprintf(download.error, sizeof(download.error), "Waiting for a valid device clock."); return;
    }
    if (!download.route.id[0] || strspn(download.route.id, "0123456789") != strlen(download.route.id)) {
        snprintf(download.error, sizeof(download.error), "Invalid Komoot route ID."); return;
    }
    KomootPage auth = {};
    if (!authenticate(auth)) {
        snprintf(download.error, sizeof(download.error), "%s", auth.error); return;
    }
    char url[128];
    snprintf(url, sizeof(url), "https://api.komoot.de/v007/tours/%s.gpx", download.route.id);
    Body body = {};
    body.limit = MAX_GPX;
    int status = 0;
    bool ok = get(url, username, token, false, body, status, true);
    if (!ok || status != 200) {
        if (status == 401 || status == 403) {
            memset(username, 0, sizeof(username)); memset(token, 0, sizeof(token));
        }
        if (body.overflow) snprintf(download.error, sizeof(download.error), "GPX exceeds the 2 MB limit.");
        else if (!status) snprintf(download.error, sizeof(download.error), "Could not download the GPX.");
        else snprintf(download.error, sizeof(download.error), "GPX download failed (HTTP %d).", status);
        release(body); return;
    }
    // Prepare the overlay on the worker, keeping XML parsing off the UI task.
    auto result = gpx_overlay_build(body.data, body.length, download.overlay);
    if (result != GpxOverlayResult::Ok) {
        const char *message = result == GpxOverlayResult::NoTrack ? "GPX has no usable track." :
            result == GpxOverlayResult::TooLong ? "GPX route is too long." :
            result == GpxOverlayResult::NoMemory ? "Not enough memory for route." : "Invalid GPX file.";
        snprintf(download.error, sizeof(download.error), "%s", message);
        release(body); return;
    }
    download.gpx = body.data;
    download.size = body.length;
    printf("KoRoFo GPX prepared: %u direction chevrons.\n", static_cast<unsigned>(download.overlay.count));
}

void worker(void *)
{
    Request request;
    while (true) {
        if (xQueueReceive(requests, &request, portMAX_DELAY) != pdTRUE) continue;
        if (request.kind == RequestKind::Page) {
            KomootPage page = {};
            page.page = request.page; page.request_id = request.id;
            fetch(page);
            xQueueOverwrite(results, &page);
        } else {
            KomootDownload download = {};
            download.request_id = request.id; download.route = request.route;
            fetch_gpx(download);
            if (xQueueSend(downloads, &download, portMAX_DELAY) != pdTRUE)
                komoot_release_download(download);
        }
    }
}
}

bool komoot_service_start(const KoRoFoSettings &settings)
{
    snprintf(login, sizeof(login), "%s", settings.komoot_login);
    snprintf(password, sizeof(password), "%s", settings.komoot_password);
    requests = xQueueCreate(4, sizeof(Request));
    results = xQueueCreate(1, sizeof(KomootPage));
    downloads = xQueueCreate(1, sizeof(KomootDownload));
    if (!requests || !results || !downloads || xTaskCreate(worker, "korofo_komoot", 16384, nullptr, 2, nullptr) != pdPASS) {
        if (requests) vQueueDelete(requests);
        if (results) vQueueDelete(results);
        if (downloads) vQueueDelete(downloads);
        requests = results = downloads = nullptr;
        return false;
    }
    return true;
}

bool komoot_request_page(unsigned page, uint32_t id)
{
    Request request = {};
    request.kind = RequestKind::Page; request.page = page; request.id = id;
    return requests && xQueueSend(requests, &request, 0) == pdTRUE;
}

bool komoot_take_page(KomootPage &result)
{
    return results && xQueueReceive(results, &result, 0) == pdTRUE;
}

bool komoot_request_download(const KomootRoute &route, uint32_t id)
{
    Request request = {};
    request.kind = RequestKind::Download; request.id = id; request.route = route;
    return requests && xQueueSend(requests, &request, 0) == pdTRUE;
}

bool komoot_take_download(KomootDownload &result)
{
    return downloads && xQueueReceive(downloads, &result, 0) == pdTRUE;
}

void komoot_free_gpx(char *gpx)
{
    if (gpx) heap_caps_free(gpx);
}

void komoot_release_download(KomootDownload &download)
{
    komoot_free_gpx(download.gpx);
    gpx_overlay_free(download.overlay);
    download.gpx = nullptr;
    download.size = 0;
}
