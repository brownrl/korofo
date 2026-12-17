#pragma once

#include <cstdint>
#include <cstddef>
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

// The receiver owns gpx when non-null and must release it or transfer ownership.
struct KomootDownload {
    uint32_t request_id;
    KomootRoute route;
    char *gpx;
    size_t size;
    char error[80];
};

bool komoot_request_download(const KomootRoute &route, uint32_t request_id);
bool komoot_take_download(KomootDownload &result);
void komoot_free_gpx(char *gpx);
