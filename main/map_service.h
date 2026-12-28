#pragma once

#include <cstddef>
#include "hardware.h"

void map_tile_path(const char *cell, char *path, size_t capacity);
bool map_service_start(const KoRoFoSettings &settings);
void map_service_request(double latitude, double longitude, const char *cell);
void map_service_update_position(double latitude, double longitude, const char *cell);
unsigned map_service_revision();
void map_service_stop();
