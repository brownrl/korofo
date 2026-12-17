#pragma once

#include <cstdint>
#include "hardware.h"

constexpr unsigned KOMOOT_PAGE_SIZE = 5;

struct KomootRoute {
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
