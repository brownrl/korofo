#pragma once

#include "hardware.h"

bool renderer_init(i2c_master_bus_handle_t bus);
void renderer_message(const char *message);
void renderer_map(const KoRoFoStatus &status, const char *cell, double heading);
void renderer_status(const KoRoFoStatus &status);
void renderer_activity(double kilometres, bool can_save, const char *message);
void renderer_distance();

#include "komoot_service.h"
void renderer_menu(const KoRoFoStatus &status);
void renderer_komoot(const KoRoFoStatus &status, const KomootPage &page, bool loading, bool downloading, const char *download_error);
