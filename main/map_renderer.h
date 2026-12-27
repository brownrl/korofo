#pragma once

#include "hardware.h"
#include "gpx_overlay.h"

bool renderer_init(i2c_master_bus_handle_t bus);
void renderer_message(const char *message);
void renderer_clean();
void renderer_map(const KoRoFoStatus &status, const char *cell, double heading);
void renderer_powered_off();
void renderer_status(const KoRoFoStatus &status);
void renderer_activity(double kilometres, bool can_save, bool power_off_locked);
void renderer_upload_status(const char *message);
void renderer_route_progress(const GpxRouteProgress &progress);
void renderer_distance();

#include "komoot_service.h"
void renderer_menu(const KoRoFoStatus &status);
void renderer_route_qr(const KoRoFoStatus &status);
void renderer_komoot(const KoRoFoStatus &status, const KomootPage &page, bool loading, bool downloading, const char *download_error);
