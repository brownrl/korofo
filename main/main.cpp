#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "esp_timer.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hardware.h"
#include "frontlight.h"
#include "map_cell.h"
#include "map_navigation.h"
#include "map_refresh.h"
#include "map_projection.h"
#include "map_renderer.h"
#include "map_service.h"
#include "https_slot.h"
#include "komoot_service.h"
#include "loaded_route.h"
#include "route_progress_policy.h"
#include "menu_layout.h"
#include "touch_input.h"
#include "activity_service.h"

#ifdef KOROFO_RIDE_TEST
#include "map_ride_simulation.h"

namespace {
KoRoFoStatus simulated_status(KoRoFoStatus status, int64_t now)
{
    static const int64_t start = now;
    const int64_t elapsed = now - start;
    status.gps_fix = true;
    status.satellites = 8;
    status.gps_has_course = elapsed < 60000000;
    status.gps_course_degrees = elapsed < 30000000 ? 0 : 90;
    status.gps_fix_us = start + (elapsed / 1000000) * 1000000;
    // Use one position per second, as a GPS receiver would.
    const auto fix = KoRoFoRideSimulation::position(elapsed / 1000000);
    status.latitude = fix.x;
    status.longitude = fix.y;
    return status;
}
}
#endif

#ifdef KOROFO_INDOOR_TEST
bool indoor_test_load_route();
void indoor_test_report_progress(const GpxRouteProgress &progress, bool flipped);
#endif

namespace {
enum class Screen { Map, Menu, Komoot, RouteQr };

bool status_changed(const KoRoFoStatus &a, const KoRoFoStatus &b)
{
    auto gps_level = [](const KoRoFoStatus &s) {
        return s.gps_fix ? fmin(4, fmax(1, s.satellites / 3)) : 0;
    };
    return a.battery_percent != b.battery_percent || a.usb_connected != b.usb_connected ||
           a.wifi_connected != b.wifi_connected || gps_level(a) != gps_level(b);
}

bool route_display_changed(const GpxRouteProgress &a, const GpxRouteProgress &b)
{
    return a.has_route != b.has_route || (a.has_route &&
        (a.on_route != b.on_route || std::lround(a.total / 100) != std::lround(b.total / 100) ||
         (a.on_route && std::lround(a.remaining / 100) != std::lround(b.remaining / 100))));
}
}

extern "C" void app_main()
{
    puts("KoRoFo starting.");
    if (!hardware_init_bus()) {
        puts("KoRoFo: board I2C or power expander unavailable.");
        return;
    }
    if (!renderer_init(korofo_i2c_bus())) {
        puts("KoRoFo: display initialization failed.");
        return;
    }
    if (!frontlight_start()) puts("KoRoFo frontlight could not start.");
    hardware_set_clock_from_rtc();

    bool warned = false;
    while (!hardware_mount_card()) {
        if (!warned) {
            renderer_message("You must supply a TF card for this device to work");
            warned = true;
        }
        vTaskDelay(pdMS_TO_TICKS(5000));
    }

    KoRoFoSettings settings;
    if (!hardware_read_settings(settings)) {
        puts("KoRoFo: Wi-Fi or OFFLINEMAPS_URL is missing in SETTINGS.INI.");
        renderer_message("Configure Wi-Fi and the map URL in SETTINGS.INI");
        return;
    }
    setenv("TZ", settings.timezone, 1);
    tzset();
#ifndef KOROFO_RIDE_TEST
    if (!hardware_start_gps()) {
        puts("KoRoFo: GPS initialization failed.");
        renderer_message("GPS could not be started");
        return;
    }
    hardware_start_wifi(settings);
    if (!https_slot_init()) {
        puts("KoRoFo: HTTPS initialization failed.");
        renderer_message("Network initialization failed");
        return;
    }
    if (!map_service_start(settings)) {
        puts("KoRoFo: map service could not start.");
        renderer_message("Map service could not be started");
        return;
    }

    if (!touch_input_init(korofo_i2c_bus())) puts("KoRoFo touch input unavailable.");
    if (!komoot_service_start(settings)) puts("KoRoFo Komoot service could not start.");
    if (!activity_start(settings.komoot_sport, settings.komoot_activity_name)) puts("KoRoFo activity service could not start.");
#else
    puts("KoRoFo physical ride test: 10 km/h north for 30s, east for 30s. Services disabled.");
#endif

#ifdef KOROFO_INDOOR_TEST
    if (!indoor_test_load_route()) {
        renderer_message("Indoor test route failed to load");
        return;
    }
#endif

    char cell[20] = {};
    KoRoFoStatus last = hardware_status();
#ifdef KOROFO_RIDE_TEST
    last = simulated_status(last, esp_timer_get_time());
#endif
    KoRoFoStatus drawn = last;
    MapNavigation navigation;
    double drawn_heading = 0;
    unsigned revision = map_service_revision();
    time_t last_minute = time(nullptr) / 60;
    int64_t last_map_refresh = esp_timer_get_time();
    int64_t last_status_refresh = last_map_refresh;
    bool map_dirty = false;
    bool screen_dirty = false, force_map = false, loading = false, downloading = false;
    Screen screen = Screen::Map;
    KomootPage page = {};
    KomootRoute selected = {};
    char download_error[80] = {};
    uint32_t request_id = 0;
    ActivityStatus activity = activity_status();
    bool power_locked = KoRoFoMenu::power_off_locked(activity.busy, komoot_upload_pending());
    renderer_activity(activity.distance_metres / 1000, activity.can_save, power_locked);
    int64_t navigation_fix_us = -1;
#ifndef KOROFO_RIDE_TEST
    int64_t last_fix_us = -1;
    bool recording_fix = false;
#endif
    long drawn_tenths = 0;
    GpxRouteProgress progress = {}, drawn_progress = {};
    bool progress_dirty = true, progress_has_fix = false;
    int64_t progress_fix_us = -1;
    int64_t last_progress_check_us = -1;
    double previous_route_distance = -1;
    int64_t last_distance_refresh = esp_timer_get_time();
    auto request_download = [&]() {
        download_error[0] = 0;
        downloading = komoot_request_download(selected, ++request_id);
        if (!downloading) snprintf(download_error, sizeof(download_error), "Komoot service unavailable.");
        screen_dirty = true;
    };
    auto request_page = [&](unsigned number) {
        page = {};
        download_error[0] = 0;
        page.page = number;
        loading = komoot_request_page(number, ++request_id);
        if (!loading) snprintf(page.error, sizeof(page.error), "Komoot service unavailable.");
        screen_dirty = true;
    };
    last_map_refresh = esp_timer_get_time();
#ifdef KOROFO_RIDE_TEST
    map_cell_at(last.latitude, last.longitude, cell, sizeof(cell));
    renderer_map(last, cell, drawn_heading);
#else
    renderer_map(last, nullptr, drawn_heading);
#endif

    while (true) {
        KoRoFoStatus current = hardware_status();
        int64_t now = esp_timer_get_time();
#ifdef KOROFO_RIDE_TEST
        current = simulated_status(current, now);
#else
        if (current.gps_fix && current.gps_fix_us != last_fix_us) {
            ActivityFix fix = {current.latitude, current.longitude, 0,
                static_cast<int64_t>(time(nullptr)), current.gps_fix_us / 1000, true, false};
            if (activity_submit_fix(fix)) { last_fix_us = current.gps_fix_us; recording_fix = true; }
        } else if (!current.gps_fix && recording_fix) {
            ActivityFix lost = {};
            if (activity_submit_fix(lost)) recording_fix = false;
        }
#endif
        KomootUploadResult upload;
        while (komoot_take_upload(upload)) {
            activity_upload_result(upload.success, upload.message);
            renderer_upload_status(upload.success ? "Komoot tour verified" : "Check Komoot before retrying");
            if (screen == Screen::Menu) screen_dirty = true;
        }
        ActivityStatus updated = activity_status();
        bool updated_lock = KoRoFoMenu::power_off_locked(updated.busy, komoot_upload_pending());
        if (screen == Screen::Menu && (updated.can_save != activity.can_save || updated_lock != power_locked))
            screen_dirty = true;
        activity = updated;
        power_locked = updated_lock;
        renderer_activity(activity.distance_metres / 1000, activity.can_save, power_locked);
        KoRoFoInput input;
        bool clean_requested = false;
        while (touch_input_take(input)) {
            if (input.clean_screen) clean_requested = true;
            if (input.home) {
                if (screen == Screen::Map) screen = Screen::Menu;
                else if (screen == Screen::RouteQr) screen = Screen::Menu;
                else if (screen == Screen::Komoot) { screen = Screen::Menu; ++request_id; downloading = false; }
                else { screen = Screen::Map; force_map = true; }
                screen_dirty = true;
            } else if (input.touch && screen == Screen::Menu) {
                if (KoRoFoMenu::save.contains(input.x, input.y)) {
                    if (activity.can_save && activity_request_save()) {
                        renderer_upload_status("");
                        power_locked = true;
                        renderer_activity(activity.distance_metres / 1000, false, true);
                        screen_dirty = true;
                    }
                } else if (KoRoFoMenu::reset.contains(input.x, input.y)) {
                    if (activity_request_reset()) {
                        renderer_upload_status("");
                        power_locked = true;
                        renderer_activity(activity.distance_metres / 1000, false, true);
                        screen_dirty = true;
                    }
                } else if (loaded_route() && KoRoFoMenu::route_qr.contains(input.x, input.y)) {
                    screen = Screen::RouteQr;
                    screen_dirty = true;
                } else if (KoRoFoMenu::flip.contains(input.x, input.y) && loaded_route_toggle_flip()) {
                    progress_dirty = true;
                    screen_dirty = true;
                } else if (loaded_route() && KoRoFoMenu::remove.contains(input.x, input.y)) {
                    loaded_route_clear();
                    previous_route_distance = -1;
                    progress_dirty = true;
                    screen_dirty = true;
                } else if (KoRoFoMenu::komoot.contains(input.x, input.y)) {
                    screen = Screen::Komoot;
                    request_page(0);
                } else if (KoRoFoMenu::power_off.contains(input.x, input.y)) {
                    if (KoRoFoMenu::power_off_locked(activity_status().busy, komoot_upload_pending())) continue;
                    // The status bar is cached. Check VBUS live before starting shutdown.
                    auto usb = hardware_usb_power_state();
                    if (usb == UsbPowerState::Unknown) {
                        renderer_message("Could not check USB power.");
                        vTaskDelay(pdMS_TO_TICKS(2000));
                        screen_dirty = true;
                    } else if (usb == UsbPowerState::Connected) {
                        renderer_message("Disconnect USB, then select Power Off");
                        vTaskDelay(pdMS_TO_TICKS(2000));
                        screen_dirty = true;
                    } else {
                        // Return to the map before waiting for pending card writes.
                        KoRoFoStatus view = current;
                        double heading = drawn_heading;
                        if (view.gps_fix && navigation.initialized) {
                            view.latitude = navigation.latitude;
                            view.longitude = navigation.longitude;
                            heading = navigation.heading;
                        } else if (!view.gps_fix && drawn.gps_fix) {
                            // Keep the last displayed map even if the fix was lost in the menu.
                            view = drawn;
                        }
                        char map_cell[20] = {};
                        if (view.gps_fix) map_cell_at(view.latitude, view.longitude, map_cell, sizeof(map_cell));
                        renderer_map(view, map_cell, heading);
                        ActivityStatus final_activity = {};
                        if (!activity_stop_and_reset(final_activity)) {
                            renderer_message("Could not clear ride. Restarting.");
                            vTaskDelay(pdMS_TO_TICKS(3000));
                            esp_restart();
                        }
                        map_service_stop();
                        // Keep the final map and statistics visible, even though
                        // the active ride and in-memory route are now discarded.
                        loaded_route_clear();
                        renderer_activity(final_activity.distance_metres / 1000, final_activity.can_save, false);
                        renderer_status(hardware_status());
                        renderer_distance();
                        renderer_powered_off();
                        hardware_power_off();
                        // If the charger could not cut power, restart the stopped services.
                        vTaskDelay(pdMS_TO_TICKS(5000));
                        renderer_message("Power off failed. Restarting.");
                        esp_restart();
                    }
                }
            } else if (input.touch && screen == Screen::RouteQr) {
                if (KoRoFoMenu::qr_close.contains(input.x, input.y)) {
                    screen = Screen::Menu;
                    screen_dirty = true;
                }
            } else if (input.touch && screen == Screen::Komoot) {
                if (KoRoFoMenu::back.contains(input.x, input.y)) {
                    screen = Screen::Menu; ++request_id; downloading = false; screen_dirty = true;
                } else if (!loading && !downloading && download_error[0] && KoRoFoMenu::retry.contains(input.x, input.y)) {
                    request_download();
                } else if (!loading && !downloading && !download_error[0] && page.error[0] && KoRoFoMenu::retry.contains(input.x, input.y)) {
                    request_page(page.page);
                } else if (!loading && !downloading && !download_error[0] && !page.error[0]) {
                    if (KoRoFoMenu::previous.contains(input.x, input.y) && page.page > 0) {
                        request_page(page.page - 1);
                    } else if (page.has_next && KoRoFoMenu::next.contains(input.x, input.y)) {
                        request_page(page.page + 1);
                    } else {
                        for (unsigned i = 0; i < page.count; ++i) {
                            if (KoRoFoMenu::route_arrow(i).contains(input.x, input.y)) {
                                selected = page.routes[i];
                                request_download();
                                break;
                            }
                        }
                    }
                }
            }
        }
        KomootPage result;
        if (komoot_take_page(result) && screen == Screen::Komoot && result.request_id == request_id) {
            page = result; loading = false; screen_dirty = true;
        }
        KomootDownload download;
        if (komoot_take_download(download)) {
            if (screen == Screen::Komoot && downloading && download.request_id == request_id) {
                downloading = false;
                if (loaded_route_set(download)) {
                    previous_route_distance = -1;
                    progress_dirty = true;
                    screen = Screen::Menu;
                    printf("KoRoFo loaded a Komoot GPX (%u bytes).\n", static_cast<unsigned>(loaded_route()->size));
                } else {
                    snprintf(download_error, sizeof(download_error), "%s", download.error[0] ? download.error : "Could not load the route.");
                }
                screen_dirty = true;
            }
            komoot_release_download(download);
        }
        const LoadedRoute *route = loaded_route();
        if ((route || progress_dirty) && KoRoFoRouteProgress::check_due(
                now, last_progress_check_us, progress_dirty, current.gps_fix, progress_has_fix,
                current.gps_fix_us != progress_fix_us)) {
            progress = route ? gpx_route_progress(route->overlay, current.latitude, current.longitude,
                                                   route->flipped, current.gps_fix, previous_route_distance) : GpxRouteProgress{};
            if (route && progress.on_route)
                previous_route_distance = route->flipped ? progress.remaining : progress.total - progress.remaining;
            progress_has_fix = current.gps_fix;
            progress_fix_us = current.gps_fix_us;
            last_progress_check_us = now;
            progress_dirty = false;
            renderer_route_progress(progress);
#ifdef KOROFO_INDOOR_TEST
            indoor_test_report_progress(progress, route && route->flipped);
#endif
        }
        char current_cell[20] = {};
        if (current.gps_fix && map_cell_at(current.latitude, current.longitude, current_cell, sizeof(current_cell))) {
            if (current.gps_fix_us != navigation_fix_us) {
                navigation.update(current.latitude, current.longitude, current.gps_has_course, current.gps_course_degrees);
                navigation_fix_us = current.gps_fix_us;
#ifndef KOROFO_RIDE_TEST
                map_service_update_position(current.latitude, current.longitude, current_cell);
#endif
            }
            if (strcmp(cell, current_cell) != 0) {
                snprintf(cell, sizeof(cell), "%s", current_cell);
                printf("KoRoFo entered H3 cell %s.\n", cell);
#ifndef KOROFO_RIDE_TEST
                map_service_request(current.latitude, current.longitude, cell);
#endif
                map_dirty = true;
            }
            if (map_view_changed(navigation, drawn.gps_fix, drawn.latitude, drawn.longitude, drawn_heading))
                map_dirty = true;
        } else {
            navigation.reset();
            navigation_fix_us = -1;
            if (cell[0]) {
                cell[0] = 0;
                map_dirty = true;
            }
        }

        if (clean_requested) {
            renderer_clean();
            if (screen == Screen::Map) force_map = true;
            else screen_dirty = true;
        }

        unsigned current_revision = map_service_revision();
        if (current_revision != revision) { revision = current_revision; map_dirty = true; }
        if (screen_dirty && screen != Screen::Map) {
            if (screen == Screen::Menu) renderer_menu(current);
            else if (screen == Screen::RouteQr) renderer_route_qr(current);
            else renderer_komoot(current, page, loading, downloading, download_error);
            screen_dirty = false;
            last_status_refresh = esp_timer_get_time();
            last_distance_refresh = last_status_refresh;
            drawn_tenths = lround(activity.distance_metres / 100.0);
            drawn_progress = progress;
            last_minute = time(nullptr) / 60;
            last = current;
        } else if (screen == Screen::Map && map_refresh_due(force_map, map_dirty, now, last_map_refresh)) {
            KoRoFoStatus view = current;
            if (navigation.initialized) {
                view.latitude = navigation.latitude;
                view.longitude = navigation.longitude;
            }
            double gps_lag = 0, view_movement = 0;
            if (current.gps_fix && view.gps_fix) {
                const MapPoint lag = project_map_position(current.latitude, current.longitude, view.latitude, view.longitude);
                gps_lag = std::hypot(lag.x, lag.y);
            }
            if (drawn.gps_fix && view.gps_fix) {
                const MapPoint movement = project_map_position(view.latitude, view.longitude, drawn.latitude, drawn.longitude);
                view_movement = std::hypot(movement.x, movement.y);
            }
            drawn_heading = navigation.heading;
            const int64_t render_start = esp_timer_get_time();
            const int64_t start_gap = render_start - last_map_refresh;
            last_map_refresh = render_start;
            renderer_map(view, cell, drawn_heading);
            const int64_t render_end = esp_timer_get_time();
            std::printf("KoRoFo map timing: start gap %.2fs, draw %.2fs, GPS lag %.1fm, view moved %.1fm.\n",
                        start_gap / 1000000.0, (render_end - render_start) / 1000000.0, gps_lag, view_movement);
            drawn = view;
            last_status_refresh = last_distance_refresh = render_end;
            drawn_tenths = lround(activity.distance_metres / 100.0);
            drawn_progress = progress;
            last_minute = time(nullptr) / 60;
            map_dirty = false;
            force_map = false;
            screen_dirty = false;
            last = current;
        } else if (status_changed(current, last) &&
                   now - last_status_refresh >= 5000000) {
            renderer_status(current);
            last_status_refresh = esp_timer_get_time();
            last = current;
        }
        long tenths = lround(activity.distance_metres / 100.0);
        if ((tenths != drawn_tenths || route_display_changed(progress, drawn_progress) ||
             time(nullptr) / 60 != last_minute) &&
            now - last_distance_refresh >= 5000000) {
            renderer_distance();
            drawn_tenths = tenths;
            drawn_progress = progress;
            last_minute = time(nullptr) / 60;
            last_distance_refresh = esp_timer_get_time();
        }
        // Wake at the next map deadline when a redraw is pending. This avoids
        // adding the display time and a whole polling interval to each frame.
        int64_t delay_ms = 500;
        if (screen == Screen::Map && map_dirty) {
            const int64_t remaining = last_map_refresh + map_refresh_min_us - esp_timer_get_time();
            if (remaining <= 0) delay_ms = 1;
            else if (remaining < 500000) delay_ms = (remaining + 999) / 1000;
        }
        vTaskDelay(pdMS_TO_TICKS(delay_ms) > 0 ? pdMS_TO_TICKS(delay_ms) : 1);
    }
}
