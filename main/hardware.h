#pragma once

#include <cstddef>
#include <cstdint>
#include "driver/i2c_master.h"

struct KoRoFoSettings {
    char ssid[33];
    char password[65];
    char maps_url[256];
    char timezone[80];
    char komoot_login[192];
    char komoot_password[192];
    char komoot_sport[32];
    char komoot_visibility[8];
    char komoot_activity_name[96];
};

struct KoRoFoStatus {
    bool gps_fix;
    double latitude;
    double longitude;
    int satellites;
    int battery_percent;
    bool usb_connected;
    bool wifi_connected;
    int64_t gps_fix_us;
    float gps_elevation;
    bool gps_has_elevation;
    bool gps_has_course;
    double gps_course_degrees;
};

bool hardware_init_bus();
bool hardware_function_pressed(bool &pressed);
i2c_master_bus_handle_t korofo_i2c_bus();
bool hardware_mount_card();
bool hardware_read_settings(KoRoFoSettings &settings);
bool hardware_start_gps();
void hardware_start_wifi(const KoRoFoSettings &settings);
KoRoFoStatus hardware_status();
bool hardware_wifi_connected();
void hardware_request_wifi_reconnect();
enum class UsbPowerState { Disconnected, Connected, Unknown };
UsbPowerState hardware_usb_power_state();
void hardware_set_clock_from_rtc();
bool hardware_power_off();
