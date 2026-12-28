#pragma once

#include <cstdint>
#include <cstddef>
#include "gpx_overlay.h"
struct KoRoFoSettings;

constexpr unsigned KOMOOT_PAGE_SIZE = 5;

struct KomootRoute {
    char id[32];
    char name[128];
    float distance_km;
    float elevation_m;
    bool has_distance, has_elevation;
};

struct KomootPage {
    uint32_t request_id;
    unsigned page, count;
    bool has_next;
    char error[80];
    KomootRoute routes[KOMOOT_PAGE_SIZE];
};

bool komoot_service_start(const KoRoFoSettings &settings);
bool komoot_request_page(unsigned page, uint32_t request_id);
bool komoot_take_page(KomootPage &result);

// The receiver owns the GPX and overlay and must release or transfer them.
struct KomootDownload {
    uint32_t request_id;
    KomootRoute route;
    char *gpx;
    size_t size;
    GpxOverlay overlay;
    char error[80];
};

bool komoot_request_download(const KomootRoute &route, uint32_t request_id);
bool komoot_take_download(KomootDownload &result);
void komoot_free_gpx(char *gpx);
void komoot_release_download(KomootDownload &download);

struct KomootUploadResult {
    bool success;
    bool uploaded;
    char message[80];
};
// Uploads the saved GPX as a completed activity in the background.
bool komoot_request_upload(const char *path, double distance_metres);
bool komoot_upload_pending();
bool komoot_take_upload(KomootUploadResult &result);
