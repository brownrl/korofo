#include "komoot_service.h"
#include "activity_upload_status.h"
#include "komoot_upload_stream.h"
#include "https_slot.h"
#include "hardware.h"
#include "komoot_profile.h"

#include <cstdio>
#include <cerrno>
#include <algorithm>
#include <cstring>
#include <cmath>
#include <ctime>
#include <atomic>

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
enum class RequestKind { Page, Download, Upload };
struct Request { RequestKind kind; unsigned page; uint32_t id; KomootRoute route; char path[160]; double distance_metres; };
QueueHandle_t requests = nullptr, results = nullptr, downloads = nullptr, uploads = nullptr;
std::atomic<unsigned> uploads_pending{0};
char login[192], password[192], username[192], token[256];
char upload_sport[32] = "mtb", upload_visibility[8] = "public";
char upload_name[KOMOOT_ACTIVITY_NAME_SIZE] = "MTB Ride";

struct Body { char *data; size_t length, capacity; bool overflow; size_t limit; };

bool append_body(Body &body, const char *data_in, size_t length)
{
    size_t limit = body.limit ? body.limit : MAX_BODY;
    if (length > limit - body.length) { body.overflow = true; return false; }
    size_t needed = body.length + length + 1;
    if (needed > body.capacity) {
        size_t capacity = body.capacity ? body.capacity : 4096;
        while (capacity < needed) capacity *= 2;
        if (capacity > limit + 1) capacity = limit + 1;
        auto *data = static_cast<char *>(heap_caps_realloc(body.data, capacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!data) return false;
        body.data = data;
        body.capacity = capacity;
    }
    memcpy(body.data + body.length, data_in, length);
    body.length += length;
    body.data[body.length] = 0;
    return true;
}

esp_err_t collect(esp_http_client_event_t *event)
{
    if (event->event_id != HTTP_EVENT_ON_DATA || event->data_len <= 0) return ESP_OK;
    auto *body = static_cast<Body *>(event->user_data);
    return append_body(*body, static_cast<const char *>(event->data), event->data_len) ? ESP_OK : ESP_FAIL;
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

bool basic_auth(const char *user, const char *secret, char *authorization, size_t capacity)
{
    char credentials[450];
    int length = snprintf(credentials, sizeof(credentials), "%s:%s", user, secret);
    if (capacity < 8 || length < 0 || static_cast<size_t>(length) >= sizeof(credentials)) return false;
    size_t encoded = 0;
    memcpy(authorization, "Basic ", 6);
    int error = mbedtls_base64_encode(reinterpret_cast<unsigned char *>(authorization + 6),
        capacity - 7, &encoded, reinterpret_cast<const unsigned char *>(credentials), length);
    memset(credentials, 0, sizeof(credentials));
    if (error) return false;
    authorization[6 + encoded] = 0;
    return true;
}

bool get(const char *url, const char *user, const char *secret, bool hal, Body &body, int &status,
         bool gpx = false, char *diagnostic = nullptr, size_t diagnostic_size = 0)
{
    char authorization[620];
    if (!basic_auth(user, secret, authorization, sizeof(authorization))) return false;
    HttpsSlot slot;
    if (!slot) { memset(authorization, 0, sizeof(authorization)); return false; }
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
    if (diagnostic && diagnostic_size) {
        int tls_error = 0, tls_flags = 0;
        esp_err_t tls = esp_http_client_get_and_clear_last_tls_error(client, &tls_error, &tls_flags);
        snprintf(diagnostic, diagnostic_size,
            "GET: %s, HTTP %d, %u bytes, TLS=%s, mbedTLS=%d, flags=0x%x, socket errno=%d.",
            esp_err_to_name(result), status, static_cast<unsigned>(body.length), esp_err_to_name(tls),
            tls_error, tls_flags, esp_http_client_get_errno(client));
    }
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

bool authenticate(KomootPage &page, char *diagnostic = nullptr, size_t diagnostic_size = 0)
{
    if (username[0] && token[0]) return true;
    char encoded[sizeof(login) * 3 + 1], url[sizeof(encoded) + 64];
    encode_segment(login, encoded, sizeof(encoded));
    snprintf(url, sizeof(url), "https://api.komoot.de/v006/account/email/%s/", encoded);
    Body body = {};
    int status = 0;
    bool ok = get(url, login, password, false, body, status, false, diagnostic, diagnostic_size);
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
    if (!hardware_wifi_connected()) {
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
    if (!hardware_wifi_connected()) {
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

bool set_tour_visibility(const char *id, char *diagnostic, size_t diagnostic_size)
{
    char url[128], authorization[620];
    snprintf(url, sizeof(url), "https://api.komoot.de/v007/tours/%s", id);
    if (!basic_auth(username, token, authorization, sizeof(authorization))) return false;
    HttpsSlot slot;
    if (!slot) { memset(authorization, 0, sizeof(authorization)); return false; }
    esp_http_client_config_t config = {};
    config.url = url; config.method = HTTP_METHOD_PATCH; config.timeout_ms = 25000;
    config.crt_bundle_attach = esp_crt_bundle_attach; config.disable_auto_redirect = true;
    auto client = esp_http_client_init(&config);
    if (!client) { memset(authorization, 0, sizeof(authorization)); return false; }
    esp_http_client_set_header(client, "Authorization", authorization);
    esp_http_client_set_header(client, "User-Agent", "kompy/0.2.0 (+https://github.com/Tsadoq/kompy)");
    esp_http_client_set_header(client, "Content-Type", "application/json");
    char payload[32];
    int payload_length = snprintf(payload, sizeof(payload), "{\"status\":\"%s\"}", upload_visibility);
    esp_http_client_set_post_field(client, payload, payload_length);
    esp_err_t error = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    int tls_error = 0, tls_flags = 0;
    esp_err_t tls = esp_http_client_get_and_clear_last_tls_error(client, &tls_error, &tls_flags);
    snprintf(diagnostic, diagnostic_size,
        "PATCH: %s, HTTP %d, TLS=%s, mbedTLS=%d, flags=0x%x, socket errno=%d.",
        esp_err_to_name(error), status, esp_err_to_name(tls), tls_error, tls_flags,
        esp_http_client_get_errno(client));
    esp_http_client_cleanup(client);
    memset(authorization, 0, sizeof(authorization));
    return error == ESP_OK && status >= 200 && status < 300;
}

KomootUploadResult upload_activity(const char *path, double distance_metres, char *detail, size_t detail_size)
{
    KomootUploadResult result = {};
    auto fail = [&](const char *message) {
        snprintf(result.message, sizeof(result.message), "%s", message);
        if (!*detail) snprintf(detail, detail_size, "Internal RAM free: %u bytes, largest block: %u bytes. PSRAM free: %u bytes.",
            static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
            static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)),
            static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)));
        return result;
    };
    if (!login[0] || !password[0]) return fail("Saved on TF card. Set Komoot credentials.");
    if (!hardware_wifi_connected()) return fail("Saved on TF card. Wi-Fi is offline.");
    if (time(nullptr) < 1735689600) return fail("Saved on TF card. Device clock not ready.");
    KomootPage auth = {};
    char login_detail[256] = {};
    if (!authenticate(auth, login_detail, sizeof(login_detail))) {
        snprintf(detail, detail_size, "Komoot login: %s %s", auth.error, login_detail);
        return fail("Saved on TF card. Komoot login failed.");
    }
    FILE *file = fopen(path, "rb");
    if (!file) {
        int error = errno;
        snprintf(detail, detail_size, "Opening saved GPX: %s (errno %d).", strerror(error), error);
        return fail("Saved on TF card. Could not open GPX.");
    }
    if (fseek(file, 0, SEEK_END) != 0) { fclose(file); return fail("Could not read saved GPX."); }
    long length = ftell(file);
    if (length <= 0 || length > 16 * 1024 * 1024 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file); return fail("Saved GPX is too large or unreadable.");
    }
    char authorization[620];
    if (!basic_auth(username, token, authorization, sizeof(authorization))) {
        fclose(file); return fail("Komoot authentication failed.");
    }
    HttpsSlot slot;
    if (!slot) {
        fclose(file); memset(authorization, 0, sizeof(authorization));
        return fail("Could not start Komoot upload.");
    }
    // Matches kompy upload_tour for a GPX completed activity.
    esp_http_client_config_t config = {};
    char title[sizeof(upload_name) * 3 + 1], url[512];
    encode_segment(upload_name, title, sizeof(title));
    snprintf(url, sizeof(url), "https://api.komoot.de/v007/tours/?data_type=gpx&sport=%s&name=%s&status=%s",
             upload_sport, title, upload_visibility);
    config.url = url;
    config.method = HTTP_METHOD_POST; config.timeout_ms = 30000;
    config.buffer_size = 4096; config.buffer_size_tx = 1024;
    config.crt_bundle_attach = esp_crt_bundle_attach; config.disable_auto_redirect = true;
    auto client = esp_http_client_init(&config);
    if (!client) { fclose(file); memset(authorization, 0, sizeof(authorization)); return fail("Could not start Komoot upload."); }
    esp_http_client_set_header(client, "Authorization", authorization);
    esp_http_client_set_header(client, "User-Agent", "kompy/0.2.0 (+https://github.com/Tsadoq/kompy)");
    esp_http_client_set_header(client, "Content-Type", "application/octet-stream");
    esp_http_client_set_header(client, "Accept", "application/hal+json");
    unsigned free_before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    unsigned largest_before = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    esp_err_t open_error = esp_http_client_open(client, length);
    size_t sent = 0;
    bool ok = open_error == ESP_OK && komoot_send_upload(length, sent,
        [&](char *buffer, size_t size) { return fread(buffer, 1, size, file); },
        [&](const char *buffer, size_t size) { return esp_http_client_write(client, buffer, size); });
    int status = 0;
    int64_t headers = -1;
    bool response_ok = false;
    Body response = {};
    if (ok && sent == static_cast<size_t>(length) && (headers = esp_http_client_fetch_headers(client)) >= 0) {
        status = esp_http_client_get_status_code(client);
        response_ok = komoot_read_upload_response(
            [&](char *out, size_t size) { return esp_http_client_read(client, out, size); },
            [&](const char *data, size_t size) { return append_body(response, data, size); },
            [&] { return esp_http_client_is_complete_data_received(client); });
    }
    int tls_error = 0, tls_flags = 0;
    esp_err_t transport_error = esp_http_client_get_and_clear_last_tls_error(client, &tls_error, &tls_flags);
    int socket_error = esp_http_client_get_errno(client);
    snprintf(detail, detail_size,
        "Upload: open=%s, sent=%u/%ld bytes, headers=%lld, HTTP=%d, response=%u bytes (%s). "
        "TLS=%s, mbedTLS=%d, flags=0x%x, socket errno=%d. Internal RAM before open: %u free, largest %u bytes.",
        esp_err_to_name(open_error), static_cast<unsigned>(sent), length, static_cast<long long>(headers),
        status, static_cast<unsigned>(response.length), response_ok ? "complete" : "incomplete",
        esp_err_to_name(transport_error), tls_error, tls_flags, socket_error, free_before, largest_before);
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    slot.release();
    fclose(file);
    memset(authorization, 0, sizeof(authorization));
    printf("KoRoFo Komoot upload: open %s, sent %u/%ld bytes, headers %lld, HTTP %d, response %u bytes (%s).\n",
           esp_err_to_name(open_error), static_cast<unsigned>(sent), length, static_cast<long long>(headers), status,
           static_cast<unsigned>(response.length), response_ok ? "complete" : "incomplete");
    if (!status) {
        release(response);
        return fail("Upload unconfirmed. Check Komoot before retrying.");
    }
    if (status < 200 || status >= 300) {
        snprintf(result.message, sizeof(result.message), "Saved on TF card. Komoot HTTP %d.", status);
        // Keep a short server-provided error message when one is available.
        if (response_ok && response.data && response.length <= 4096) {
            cJSON *error_json = cJSON_ParseWithLength(response.data, response.length);
            const char *keys[] = {"message", "error", "detail", "title"};
            for (const char *key : keys) {
                cJSON *value = error_json ? cJSON_GetObjectItemCaseSensitive(error_json, key) : nullptr;
                if (!cJSON_IsString(value) || !value->valuestring || !*value->valuestring) continue;
                size_t used = strlen(detail);
                if (used < detail_size) snprintf(detail + used, detail_size - used, " Komoot: %.160s", value->valuestring);
                break;
            }
            cJSON_Delete(error_json);
        }
        release(response);
        return result;
    }
    cJSON *json = response_ok && response.data ? cJSON_ParseWithLength(response.data, response.length) : nullptr;
    char id[32] = {};
    bool have_id = json && copy_string(cJSON_GetObjectItemCaseSensitive(json, "id"), id, sizeof(id)) &&
        strspn(id, "0123456789") == strlen(id);
    cJSON *visibility = json ? cJSON_GetObjectItemCaseSensitive(json, "status") : nullptr;
    bool matches_visibility = cJSON_IsString(visibility) && !strcmp(visibility->valuestring, upload_visibility);
    cJSON_Delete(json);
    release(response);
    if (!have_id) return fail("Upload unconfirmed. Check Komoot before retrying.");
    printf("KoRoFo Komoot upload: tour %s accepted (HTTP %d).\n", id, status);
    bool verified = false;
    char tour_url[128];
    snprintf(tour_url, sizeof(tour_url), "https://api.komoot.de/v007/tours/%s", id);
    for (unsigned attempt = 0; attempt < 4; ++attempt) {
        if (attempt) vTaskDelay(pdMS_TO_TICKS(3000 * attempt));
        Body tour = {};
        int tour_status = 0;
        char fetch_detail[256] = {};
        bool fetched = get(tour_url, username, token, true, tour, tour_status, false,
                           fetch_detail, sizeof(fetch_detail));
        cJSON *details = fetched && tour_status == 200 ? cJSON_ParseWithLength(tour.data, tour.length) : nullptr;
        cJSON *distance = details ? cJSON_GetObjectItemCaseSensitive(details, "distance") : nullptr;
        cJSON *map = details ? cJSON_GetObjectItemCaseSensitive(details, "map_image") : nullptr;
        bool has_map = (cJSON_IsObject(map) && map->child) ||
            (cJSON_IsString(map) && map->valuestring && *map->valuestring);
        if (has_map && cJSON_IsNumber(distance) && komoot_distance_matches(distance->valuedouble, distance_metres))
            verified = true;
        cJSON *visibility = details ? cJSON_GetObjectItemCaseSensitive(details, "status") : nullptr;
        if (cJSON_IsString(visibility)) matches_visibility = !strcmp(visibility->valuestring, upload_visibility);
        printf("KoRoFo Komoot verify: tour %s, attempt %u, HTTP %d, distance %.1f/%.1f m, map %s.\n",
               id, attempt + 1, tour_status, cJSON_IsNumber(distance) ? distance->valuedouble : -1.0,
               distance_metres, has_map ? "ready" : "pending");
        if (!verified) snprintf(detail, detail_size,
            "Tour %s verification attempt %u: HTTP %d, distance %.1f/%.1f m, map %s. %s",
            id, attempt + 1, tour_status, cJSON_IsNumber(distance) ? distance->valuedouble : -1.0,
            distance_metres, has_map ? "ready" : "pending", fetch_detail);
        cJSON_Delete(details);
        release(tour);
        if (verified) break;
    }
    result.uploaded = verified;
    char privacy_detail[256] = {};
    if (!matches_visibility && !set_tour_visibility(id, privacy_detail, sizeof(privacy_detail))) {
        snprintf(result.message, sizeof(result.message), "Tour %.24s uploaded. Check Komoot privacy settings.", id);
        snprintf(detail, detail_size, "Tour %s: could not confirm or set requested visibility (%s).%s %s",
                 id, upload_visibility, verified ? "" : " Tour verification is also incomplete.", privacy_detail);
        return result;
    }
    if (!verified) {
        snprintf(result.message, sizeof(result.message), "Tour %.24s is unconfirmed. Check Komoot before retrying.", id);
        return result;
    }
    result.success = true;
    snprintf(result.message, sizeof(result.message), "Saved and verified as Komoot tour %.24s.", id);
    snprintf(detail, detail_size, "Komoot tour %s, distance %.1f m.", id, distance_metres);
    return result;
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
        } else if (request.kind == RequestKind::Download) {
            KomootDownload download = {};
            download.request_id = request.id; download.route = request.route;
            fetch_gpx(download);
            if (xQueueSend(downloads, &download, portMAX_DELAY) != pdTRUE)
                komoot_release_download(download);
        } else {
            char detail[512] = {};
            KomootUploadResult result = upload_activity(request.path, request.distance_metres, detail, sizeof(detail));
            if (!activity_write_upload_status(request.path, result.uploaded, result.success, result.message, detail))
                puts("KoRoFo could not write activity upload status file.");
            xQueueSend(uploads, &result, portMAX_DELAY);
            --uploads_pending;
        }
    }
}
}

bool komoot_service_start(const KoRoFoSettings &settings)
{
    snprintf(login, sizeof(login), "%s", settings.komoot_login);
    snprintf(password, sizeof(password), "%s", settings.komoot_password);
    snprintf(upload_sport, sizeof(upload_sport), "%s", komoot_sport_valid(settings.komoot_sport) ? settings.komoot_sport : "mtb");
    snprintf(upload_name, sizeof(upload_name), "%s", komoot_activity_name_valid(settings.komoot_activity_name) ? settings.komoot_activity_name : "MTB Ride");
    snprintf(upload_visibility, sizeof(upload_visibility), "%s", komoot_visibility_valid(settings.komoot_visibility) ? settings.komoot_visibility : "private");
    requests = xQueueCreate(4, sizeof(Request));
    results = xQueueCreate(1, sizeof(KomootPage));
    downloads = xQueueCreate(1, sizeof(KomootDownload));
    uploads = xQueueCreate(4, sizeof(KomootUploadResult));
    if (!requests || !results || !downloads || !uploads || xTaskCreate(worker, "korofo_komoot", 16384, nullptr, 2, nullptr) != pdPASS) {
        if (requests) vQueueDelete(requests);
        if (results) vQueueDelete(results);
        if (downloads) vQueueDelete(downloads);
        if (uploads) vQueueDelete(uploads);
        requests = results = downloads = uploads = nullptr;
        return false;
    }
    return true;
}

bool komoot_request_upload(const char *path, double distance_metres)
{
    if (!requests || !path || strlen(path) >= sizeof(Request::path)) return false;
    Request request = {};
    request.kind = RequestKind::Upload;
    request.distance_metres = distance_metres;
    snprintf(request.path, sizeof(request.path), "%s", path);
    ++uploads_pending;
    if (xQueueSend(requests, &request, 0) == pdTRUE) return true;
    --uploads_pending;
    return false;
}
bool komoot_upload_pending() { return uploads_pending.load() != 0; }
bool komoot_take_upload(KomootUploadResult &result)
{
    return uploads && xQueueReceive(uploads, &result, 0) == pdTRUE;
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
