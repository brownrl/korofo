#include "map_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "epdiy.h"
#include "firasans_12.h"
#include "firasans_20.h"
#include "fonts/fira_bold_16.h"
#include "fonts/fira_bold_20.h"
#include "fonts/fira_bold_status_24.h"
#include "fonts/fira_bold_status_24_narrow.h"
#include "fonts/fira_bold_powered_off.h"
#include "menu_layout.h"
#include "status_bar_layout.h"
#include "loaded_route.h"
#include "esp_heap_caps.h"
#include "h3/h3api.h"
#include "miniz.h"
#include "map_cell.h"
#include "map_layout.h"
#include "map_navigation.h"
#include "map_projection.h"
#include "map_service.h"
#include "qrcodegen.h"
#ifdef KOROFO_RIDE_TEST
#include "map_ride_simulation.h"
#endif

namespace {
constexpr int WIDTH = KoRoFoStatusBar::width, HEIGHT = KoRoFoStatusBar::height;
constexpr int BAR = KoRoFoStatusBar::top_height;
constexpr int BOTTOM_BAR = KoRoFoStatusBar::bottom_height;
constexpr int MAP_BOTTOM = KoRoFoStatusBar::bottom_y;
constexpr float VIEW_WIDTH_METRES = 300.0f;
constexpr double ANCHOR_X = KoRoFoMapLayout::anchor_x;
constexpr double ANCHOR_Y = KoRoFoMapLayout::anchor_y;
constexpr uint8_t BLACK = 0x00, WHITE = 0xf0;
EpdiyHighlevelState display;
uint8_t *pixels = nullptr;
EpdDisplay_t panel;
bool first_refresh = true;
double activity_km = 0;
GpxRouteProgress route_progress = {};
bool activity_can_save = false;
bool power_off_locked = false;
char upload_status[80] = {};

void rect(int x, int y, int w, int h, uint8_t color)
{
    if (w <= 0 || h <= 0) return;
    EpdRect area = {x, y, w, h};
    epd_fill_rect(area, color, pixels);
}

void text(const char *value, int x, int y)
{
    EpdFontProperties font = epd_font_properties_default();
    epd_write_string(&FiraSans_12, value, &x, &y, pixels, &font);
}

void refresh()
{
    epd_poweron();
    if (first_refresh) epd_clear();
    enum EpdDrawError error = epd_hl_update_screen(&display, first_refresh ? MODE_GL16 : MODE_DU,
                                                   epd_ambient_temperature());
    epd_poweroff();
    if (error == EPD_DRAW_SUCCESS) first_refresh = false;
    else printf("KoRoFo e-paper update failed (0x%x).\n", error);
}

uint16_t u16(const uint8_t *p) { return p[0] | (p[1] << 8); }
int16_t i16(const uint8_t *p) { return static_cast<int16_t>(u16(p)); }
int32_t i32(const uint8_t *p)
{
    return static_cast<int32_t>(uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
        (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24));
}
uint64_t u64(const uint8_t *p)
{
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; i++) value |= uint64_t(p[i]) << (8 * i);
    return value;
}

int outcode(float x, float y)
{
    return (x < 0 ? 1 : x >= WIDTH ? 2 : 0) | (y < BAR ? 4 : y >= MAP_BOTTOM ? 8 : 0);
}

void map_line(float x0, float y0, float x1, float y1, uint8_t color = BLACK)
{
    for (int i = 0; i < 10; i++) {
        int a = outcode(x0, y0), b = outcode(x1, y1);
        if (!(a | b)) {
            epd_draw_line(std::clamp<int>(lroundf(x0), 0, WIDTH-1), std::clamp<int>(lroundf(y0), BAR, MAP_BOTTOM-1),
                          std::clamp<int>(lroundf(x1), 0, WIDTH-1), std::clamp<int>(lroundf(y1), BAR, MAP_BOTTOM-1), color, pixels);
            return;
        }
        if (a & b) return;
        int code = a ? a : b;
        float x, y;
        if (code & 4) { y = BAR; x = x0 + (x1-x0) * (y-y0) / (y1-y0); }
        else if (code & 8) { y = MAP_BOTTOM-1; x = x0 + (x1-x0) * (y-y0) / (y1-y0); }
        else if (code & 1) { x = 0; y = y0 + (y1-y0) * (x-x0) / (x1-x0); }
        else { x = WIDTH-1; y = y0 + (y1-y0) * (x-x0) / (x1-x0); }
        if (code == a) { x0 = x; y0 = y; } else { x1 = x; y1 = y; }
    }
}

void map_road_line(float x0, float y0, float x1, float y1)
{
    // Draw the neighboring pixel along the minor axis. This keeps roads two
    // pixels wide at every heading without changing route or marker strokes.
    map_line(x0, y0, x1, y1);
    if (std::fabs(x1 - x0) >= std::fabs(y1 - y0))
        map_line(x0, y0 + 1, x1, y1 + 1);
    else
        map_line(x0 + 1, y0, x1 + 1, y1);
}

#ifdef KOROFO_RIDE_TEST
unsigned draw_simulated_roads(const KoRoFoStatus &status, const MapRotation &rotation)
{
    constexpr double scale = WIDTH / VIEW_WIDTH_METRES;
    const MapPoint position = project_map_position(status.latitude, status.longitude,
        KoRoFoRideSimulation::origin_latitude, KoRoFoRideSimulation::origin_longitude);
    auto road = [&](double x0, double y0, double x1, double y1) {
        MapPoint a = rotation.screen_point({x0 - position.x, y0 - position.y}, ANCHOR_X, ANCHOR_Y, scale);
        MapPoint b = rotation.screen_point({x1 - position.x, y1 - position.y}, ANCHOR_X, ANCHOR_Y, scale);
        map_road_line(a.x, a.y, b.x, b.y);
    };
    unsigned count = 0;
    for (int i = -500; i <= 500; i += 50) {
        road(i, -500, i, 500);
        road(-500, i, 500, i);
        count += 2;
    }
    road(-500, -250, 500, 250);
    return count + 1;
}
#endif

void overlay_stroke(float x0, float y0, float x1, float y1, int radius, uint8_t color)
{
    float length = std::hypot(x1 - x0, y1 - y0);
    if (length < 0.01f) return;
    float nx = -(y1 - y0) / length, ny = (x1 - x0) / length;
    for (int i = -radius; i <= radius; ++i)
        map_line(x0 + nx * i, y0 + ny * i, x1 + nx * i, y1 + ny * i, color);
}

bool overlay_point(double lat, double lon, const KoRoFoStatus &status,
                   const MapRotation &rotation, MapPoint &screen)
{
    constexpr double rad = 0.017453292519943295;
    constexpr double scale = WIDTH / VIEW_WIDTH_METRES;
    double longitude_limit = 0.009 / std::max(0.001, std::cos(status.latitude * rad));
    if (std::fabs(lat - status.latitude) > 0.009 ||
        std::fabs(std::remainder(lon - status.longitude, 360.0)) > longitude_limit) return false;
    MapPoint displacement = project_map_position(lat, lon, status.latitude, status.longitude);
    screen = rotation.screen_point(displacement, ANCHOR_X, ANCHOR_Y, scale);
    return screen.x >= -16 && screen.x <= WIDTH + 16 && screen.y >= BAR - 16 && screen.y <= MAP_BOTTOM + 16;
}

void route_start_marker(MapPoint p)
{
    // White disk and a small black ring.
    for (int y = -12; y <= 12; ++y) {
        int outer = static_cast<int>(std::sqrt(144 - y * y));
        map_line(p.x - outer, p.y + y, p.x + outer, p.y + y, WHITE);
    }
    for (int y = -9; y <= 9; ++y) {
        int outer = static_cast<int>(std::sqrt(81 - y * y));
        if (std::abs(y) >= 6) map_line(p.x - outer, p.y + y, p.x + outer, p.y + y);
        else {
            int inner = static_cast<int>(std::sqrt(36 - y * y)) + 1;
            map_line(p.x - outer, p.y + y, p.x - inner, p.y + y);
            map_line(p.x + inner, p.y + y, p.x + outer, p.y + y);
        }
    }
}

void route_end_marker(MapPoint p, bool shared)
{
    float r = shared ? 4 : 7;
    if (!shared) {
        overlay_stroke(p.x-r, p.y-r, p.x+r, p.y+r, 4, WHITE);
        overlay_stroke(p.x-r, p.y+r, p.x+r, p.y-r, 4, WHITE);
    }
    overlay_stroke(p.x-r, p.y-r, p.x+r, p.y+r, 2, BLACK);
    overlay_stroke(p.x-r, p.y+r, p.x+r, p.y-r, 2, BLACK);
}

void draw_route_chevrons(const KoRoFoStatus &status, const MapRotation &rotation, double heading)
{
    const LoadedRoute *route = loaded_route();
    if (!route) return;
    constexpr double rad = 0.017453292519943295;
    for (size_t i = 0; i < route->overlay.count; ++i) {
        const GpxChevron &arrow = route->overlay.items[i];
        MapPoint p;
        if (!overlay_point(arrow.latitude, arrow.longitude, status, rotation, p)) continue;
        double angle = gpx_chevron_screen_angle(arrow.bearing, heading, route->flipped) * rad;
        // Forward and right vectors in screen coordinates.
        float fx = std::sin(angle), fy = -std::cos(angle), rx = -fy, ry = fx;
        float tx = p.x + 8 * fx, ty = p.y + 8 * fy;
        float lx = p.x - 5 * fx - 7 * rx, ly = p.y - 5 * fy - 7 * ry;
        float ex = p.x - 5 * fx + 7 * rx, ey = p.y - 5 * fy + 7 * ry;
        overlay_stroke(lx, ly, tx, ty, 5, WHITE);
        overlay_stroke(tx, ty, ex, ey, 5, WHITE);
        overlay_stroke(lx, ly, tx, ty, 3, BLACK);
        overlay_stroke(tx, ty, ex, ey, 3, BLACK);
    }
    if (route->overlay.has_endpoints) {
        MapPoint start, end;
        const auto [a, b] = gpx_route_endpoints(route->overlay, route->flipped);
        bool show_start = overlay_point(a.latitude, a.longitude, status, rotation, start);
        bool show_end = overlay_point(b.latitude, b.longitude, status, rotation, end);
        if (show_start) route_start_marker(start);
        if (show_end) route_end_marker(end, show_start && std::hypot(start.x-end.x, start.y-end.y) < 3);
    }
}

unsigned draw_tile(H3Index cell, const KoRoFoStatus &status, const MapRotation &rotation)
{
    char id[20], path[128];
    snprintf(id, sizeof(id), "%llx", static_cast<unsigned long long>(cell));
    map_tile_path(id, path, sizeof(path));
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    if (fseek(file, 0, SEEK_END) != 0) { fclose(file); return 0; }
    long length = ftell(file);
    if (length <= 0 || length > 512 * 1024 || fseek(file, 0, SEEK_SET) != 0) { fclose(file); return 0; }
    auto compressed = static_cast<uint8_t *>(heap_caps_malloc(length, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!compressed) { fclose(file); return 0; }
    size_t read = fread(compressed, 1, length, file);
    fclose(file);
    auto decoded = static_cast<uint8_t *>(heap_caps_malloc(1024 * 1024, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!decoded || read != static_cast<size_t>(length)) {
        heap_caps_free(compressed); heap_caps_free(decoded); return 0;
    }
    // The miniz convenience function puts its large decompressor on the task stack.
    auto inflater = static_cast<tinfl_decompressor *>(heap_caps_malloc(sizeof(tinfl_decompressor), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    size_t size = 1024 * 1024, input = length;
    if (!inflater) { heap_caps_free(compressed); heap_caps_free(decoded); return 0; }
    tinfl_init(inflater);
    tinfl_status result = tinfl_decompress(inflater, compressed, &input, decoded, decoded, &size,
        TINFL_FLAG_PARSE_ZLIB_HEADER | TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    heap_caps_free(inflater);
    heap_caps_free(compressed);
    if (result != TINFL_STATUS_DONE || size < 23 || memcmp(decoded, "H3D2", 4) ||
        decoded[4] != 7 || u64(decoded + 5) != cell) {
        heap_caps_free(decoded); return 0;
    }
    double center_lat = i32(decoded + 13) / 10000000.0;
    double center_lng = i32(decoded + 17) / 10000000.0;
    if (fabs(center_lat) > 90 || fabs(center_lng) > 180) { heap_caps_free(decoded); return 0; }
    MapPoint position = project_map_position(status.latitude, status.longitude, center_lat, center_lng);
    constexpr double scale = WIDTH / VIEW_WIDTH_METRES;
    size_t offset = 23;
    unsigned drawn = 0;
    for (unsigned segment = 0; segment < u16(decoded + 21); segment++) {
        if (size - offset < 3) break;
        unsigned count = u16(decoded + offset + 1);
        offset += 3;
        if (count > (size - offset) / 4) break;
        int32_t x = 0, y = 0;
        float previous_x = 0, previous_y = 0;
        for (unsigned i = 0; i < count; i++) {
            x += i16(decoded + offset); y += i16(decoded + offset + 2); offset += 4;
            MapPoint screen = rotation.screen_point({x - position.x, y - position.y}, ANCHOR_X, ANCHOR_Y, scale);
            float sx = screen.x, sy = screen.y;
            if (i) map_road_line(previous_x, previous_y, sx, sy);
            previous_x = sx; previous_y = sy;
        }
        if (count >= 2) drawn++;
    }
    heap_caps_free(decoded);
    return drawn;
}

void bars(int x, int level)
{
    for (int i = 0; i < 4; i++) {
        int height = 4 + i * 4;
        rect(x + i * 7, 27 - height, 5, height, i < level ? BLACK : 0xb0);
    }
}

int status_text_width(const EpdFont &face, const char *value)
{
    EpdFontProperties font = epd_font_properties_default();
    int x = 0, y = 0, x1, y1, width, height;
    epd_get_text_bounds(&face, value, &x, &y, &x1, &y1, &width, &height, &font);
    return width;
}

int four_digit_field_width(const EpdFont &face, char separator)
{
    // Reserve room for four digits and a separator, including the widest
    // advances and final glyph overhang in this font.
    int widest_advance = 0, widest_last = 0;
    for (char digit = '0'; digit <= '9'; ++digit) {
        const EpdGlyph *glyph = epd_get_glyph(&face, digit);
        if (!glyph) continue;
        widest_advance = std::max(widest_advance, static_cast<int>(glyph->advance_x));
        widest_last = std::max(widest_last, std::max(static_cast<int>(glyph->advance_x),
                                                     static_cast<int>(glyph->left + glyph->width)));
    }
    const EpdGlyph *glyph = epd_get_glyph(&face, separator);
    return 3 * widest_advance + (glyph ? glyph->advance_x : 0) + widest_last;
}

int status_text_baseline(const EpdFont &face)
{
    // EPDiy draws a glyph at baseline - top; its bounds helper uses a different vertical convention.
    int top = 0, bottom = 0;
    for (const char *p = "0123456789. KM/:-e+"; *p; ++p) {
        const EpdGlyph *glyph = epd_get_glyph(&face, *p);
        if (!glyph || !glyph->height) continue;
        top = std::min(top, -static_cast<int>(glyph->top));
        bottom = std::max(bottom, -static_cast<int>(glyph->top) + glyph->height);
    }
    return MAP_BOTTOM + 1 + (BOTTOM_BAR - 1 - (bottom - top)) / 2 - top;
}

void distance_bar()
{
    rect(0, MAP_BOTTOM, WIDTH, BOTTOM_BAR, WHITE);
    rect(0, MAP_BOTTOM, WIDTH, 1, BLACK);
    char distance[32], clock[8] = "--:--", route[48] = "--.-";
    snprintf(distance, sizeof(distance), "%.1f", KoRoFoStatusBar::display_distance_km(activity_km));
    const time_t now = time(nullptr);
    tm local = {};
    if (now > 1704067200 && localtime_r(&now, &local)) strftime(clock, sizeof(clock), "%H:%M", &local);
    if (route_progress.has_route && route_progress.on_route)
        snprintf(route, sizeof(route), "%.1f", route_progress.remaining / 1000);

    // Reserve all three cells even without a route, keeping the clock centered.
    const EpdFont *faces[] = {&FiraBold_Status24, &FiraBold_Status24Narrow, &FiraBold_20, &FiraBold_16};
    const EpdFont *face = nullptr;
    KoRoFoStatusBar::Layout layout;
    for (const EpdFont *candidate : faces) {
        int route_width = std::max(four_digit_field_width(*candidate, '.'), status_text_width(*candidate, route));
        if (KoRoFoStatusBar::place(four_digit_field_width(*candidate, '.'),
                                  four_digit_field_width(*candidate, ':'), route_width, layout)) {
            face = candidate;
            break;
        }
    }
    if (!face) {
        // Extremely large route values use a compact format to keep all fields inside the bar.
        if (route_progress.has_route && route_progress.on_route)
            snprintf(route, sizeof(route), "%.2g", route_progress.remaining / 1000);
        face = &FiraBold_16;
        int route_width = std::max(four_digit_field_width(*face, '.'), status_text_width(*face, route));
        if (!KoRoFoStatusBar::place(four_digit_field_width(*face, '.'),
                                   four_digit_field_width(*face, ':'), route_width, layout)) return;
    }
    const int baseline = status_text_baseline(*face);
    EpdFontProperties font = epd_font_properties_default();
    int x = layout.distance_x, y = baseline;
    epd_write_string(face, distance, &x, &y, pixels, &font);
    x = layout.time_x + (four_digit_field_width(*face, ':') - status_text_width(*face, clock)) / 2; y = baseline;
    epd_write_string(face, clock, &x, &y, pixels, &font);
    x = WIDTH - KoRoFoStatusBar::distance_inset - status_text_width(*face, route); y = baseline;
    epd_write_string(face, route, &x, &y, pixels, &font);
}

void status_bar(const KoRoFoStatus &s)
{
    rect(0, 0, WIDTH, BAR, WHITE);
    rect(0, BAR-1, WIDTH, 1, BLACK);
    // Battery outline and terminal.
    rect(11, 11, 29, 15, BLACK); rect(13, 13, 25, 11, WHITE); rect(40, 15, 3, 7, BLACK);
    if (s.battery_percent >= 0) rect(14, 14, (23 * s.battery_percent) / 100, 9, BLACK);
    char battery[12];
    if (s.battery_percent >= 0) snprintf(battery, sizeof(battery), "%d%%", s.battery_percent);
    else snprintf(battery, sizeof(battery), "--");
    text(battery, 48, 28);
    if (s.usb_connected) text("*", 108, 28);
#ifdef KOROFO_INDOOR_TEST
    text("TEST", 150, 28);
#endif
    text("GPS", 267, 28);
    int gps_level = s.gps_fix ? std::min(4, std::max(1, s.satellites / 3)) : 0;
    bars(320, gps_level);
    text("WiFi", 394, 28);
    // Connection indicator only. An outlined circle means disconnected.
    if (s.wifi_connected) epd_fill_circle(465, 20, 7, BLACK, pixels);
    else {
        epd_fill_circle(465, 20, 7, BLACK, pixels);
        epd_fill_circle(465, 20, 5, WHITE, pixels);
    }
}

}

void renderer_clean()
{
    if (!pixels) return;
    puts("KoRoFo cleaning the e-paper screen.");
    epd_poweron();
    // Update the driver's previous-frame buffer to white before redrawing.
    epd_hl_set_all_white(&display);
    enum EpdDrawError error = epd_hl_update_screen(&display, MODE_GC16, epd_ambient_temperature());
    if (error == EPD_DRAW_SUCCESS) {
        epd_clear();
        first_refresh = false;
    } else {
        printf("KoRoFo screen clean failed (0x%x).\n", error);
        first_refresh = true;
    }
    epd_poweroff();
}

bool renderer_init(i2c_master_bus_handle_t bus)
{
    if (!bus) return false;
    const EpdI2cConfig i2c = {.bus_handle = bus};
    const EpdInitConfig config = {.i2c = &i2c};
    panel = ED047TC1;
#ifdef KOROFO_EMULATOR
    panel.bus_speed = 8;
#else
    panel.bus_speed = 17;
#endif
    epd_init_with_config(&epd_board_v7, &panel, EPD_LUT_64K, &config);
    epd_set_vcom(1560);
    epd_set_rotation(EPD_ROT_INVERTED_PORTRAIT);
    display = epd_hl_init(nullptr);
    pixels = epd_hl_get_framebuffer(&display);
    return pixels && epd_rotated_display_width() == WIDTH && epd_rotated_display_height() == HEIGHT;
}

void renderer_message(const char *message)
{
    if (!pixels) return;
    epd_hl_set_all_white(&display);
    EpdFontProperties font = epd_font_properties_default();
    font.flags = EPD_DRAW_ALIGN_CENTER;
    int x = WIDTH / 2, y = HEIGHT / 2;
    if (strcmp(message, "You must supply a TF card for this device to work") == 0) {
        y -= 18;
        epd_write_string(&FiraSans_12, "You must supply a TF card", &x, &y, pixels, &font);
        x = WIDTH / 2; y += 36;
        epd_write_string(&FiraSans_12, "for this device to work", &x, &y, pixels, &font);
    } else {
        epd_write_string(&FiraSans_12, message, &x, &y, pixels, &font);
    }
    distance_bar();
    refresh();
}

void renderer_map(const KoRoFoStatus &status, const char *cell, double heading)
{
    if (!pixels) return;
    epd_hl_set_all_white(&display);
    unsigned segments = 0;
    const MapRotation rotation(heading);
    if (status.gps_fix && cell && *cell) {
#ifdef KOROFO_RIDE_TEST
        segments = draw_simulated_roads(status, rotation);
#else
        H3Index cells[7] = {};
        H3Index origin = strtoull(cell, nullptr, 16);
        if (gridDisk(origin, 1, cells) == E_SUCCESS) {
            for (H3Index index : cells) {
                if (!index) continue;
                LatLng center;
                if (cellToLatLng(index, &center) != E_SUCCESS) continue;
                constexpr double degrees = 57.29577951308232;
                MapPoint distance = project_map_position(center.lat * degrees, center.lng * degrees,
                                                         status.latitude, status.longitude);
                if (hypot(distance.x, distance.y) <= 2500) segments += draw_tile(index, status, rotation);
            }
        }
#endif
        draw_route_chevrons(status, rotation, heading);
        // The GPS position is at the triangle's centroid. The map rotates
        // beneath it, so its tip always points in the direction of travel.
        const int x = lround(ANCHOR_X), y = lround(ANCHOR_Y);
        using namespace KoRoFoMapLayout;
        // A white border separates the position marker from roads and route chevrons.
        epd_fill_triangle(x, y-halo_tip, x-halo_half_width, y+halo_base,
                          x+halo_half_width, y+halo_base, WHITE, pixels);
        epd_fill_triangle(x, y-position_tip, x-position_half_width, y+position_base,
                          x+position_half_width, y+position_base, BLACK, pixels);
    }
    status_bar(status);
    distance_bar();
    printf("KoRoFo map rendered: %u road segments in cached tiles, heading %.1f deg.\n", segments, heading);
    refresh();
}

void renderer_powered_off()
{
    if (!pixels || first_refresh) return;
    EpdFontProperties font = epd_font_properties_default();
    font.flags = EPD_DRAW_ALIGN_CENTER;
    const int offsets[][2] = {{-3, 0}, {3, 0}, {0, -3}, {0, 3},
                              {-2, -2}, {-2, 2}, {2, -2}, {2, 2}};
    const char *lines[] = {"powered", "off"};
    const int baselines[] = {HEIGHT / 2 - 20, HEIGHT / 2 + 80};
    // A small white outline keeps the lettering legible without clearing the map.
    font.fg_color = 15;
    for (unsigned line = 0; line < 2; ++line) {
        for (const auto &offset : offsets) {
            int x = WIDTH / 2 + offset[0], y = baselines[line] + offset[1];
            epd_write_string(&FiraBold_PoweredOff, lines[line], &x, &y, pixels, &font);
        }
    }
    font.fg_color = 0;
    for (unsigned line = 0; line < 2; ++line) {
        int x = WIDTH / 2, y = baselines[line];
        epd_write_string(&FiraBold_PoweredOff, lines[line], &x, &y, pixels, &font);
    }
    EpdRect area = {0, HEIGHT / 2 - 110, WIDTH, 220};
    epd_poweron();
    const enum EpdDrawError error = epd_hl_update_area(&display, MODE_DU, epd_ambient_temperature(), area);
    epd_poweroff();
    if (error == EPD_DRAW_SUCCESS) puts("KoRoFo powered-off label displayed.");
    else printf("KoRoFo powered-off label update failed (0x%x).\n", error);
}

void renderer_status(const KoRoFoStatus &status)
{
    if (!pixels || first_refresh) return;
    status_bar(status);
    EpdRect area = {0, 0, WIDTH, BAR};
    epd_poweron();
    enum EpdDrawError error = epd_hl_update_area(&display, MODE_DU, epd_ambient_temperature(), area);
    epd_poweroff();
    if (error != EPD_DRAW_SUCCESS) printf("KoRoFo status update failed (0x%x).\n", error);
}

void renderer_activity(double kilometres, bool can_save, bool locked)
{
    activity_km = kilometres;
    activity_can_save = can_save;
    power_off_locked = locked;
}

void renderer_upload_status(const char *message)
{
    snprintf(upload_status, sizeof(upload_status), "%s", message ? message : "");
}

void renderer_route_progress(const GpxRouteProgress &progress) { route_progress = progress; }

void renderer_distance()
{
    if (!pixels || first_refresh) return;
    distance_bar();
    EpdRect area = {0, MAP_BOTTOM, WIDTH, BOTTOM_BAR};
    epd_poweron();
    enum EpdDrawError error = epd_hl_update_area(&display, MODE_DU, epd_ambient_temperature(), area);
    epd_poweroff();
    if (error != EPD_DRAW_SUCCESS) printf("KoRoFo distance update failed (0x%x).\n", error);
}

namespace {
void label(const char *value, int x, int y)
{
    EpdFontProperties font = epd_font_properties_default();
    epd_write_string(&FiraSans_20, value, &x, &y, pixels, &font);
}

void font_label(const EpdFont &face, const char *value, int x, int y, bool centered = false)
{
    EpdFontProperties font = epd_font_properties_default();
    font.fallback_glyph = '?';
    if (centered) font.flags = EPD_DRAW_ALIGN_CENTER;
    epd_write_string(&face, value, &x, &y, pixels, &font);
}

void button(KoRoFoMenu::Rect box, const char *value, bool enabled = true, bool selected = false)
{
    uint8_t border = enabled ? BLACK : 0xb0;
    if (selected) rect(box.x, box.y, box.w, box.h, BLACK);
    rect(box.x, box.y, box.w, 2, border);
    rect(box.x, box.y + box.h - 2, box.w, 2, border);
    rect(box.x, box.y, 2, box.h, border);
    rect(box.x + box.w - 2, box.y, 2, box.h, border);
    EpdFontProperties font = epd_font_properties_default();
    font.flags = EPD_DRAW_ALIGN_CENTER;
    if (selected) { font.fg_color = 15; font.bg_color = 0; }
    else if (!enabled) font.fg_color = 8;
    int x = box.x + box.w / 2, y = box.y + box.h / 2 + 8;
    epd_write_string(&FiraSans_20, value, &x, &y, pixels, &font);
}

int label_width(const char *value)
{
    EpdFontProperties font = epd_font_properties_default();
    int x = 0, y = 0, x1, y1, width, height;
    font.fallback_glyph = '?';
    epd_get_text_bounds(&FiraBold_16, value, &x, &y, &x1, &y1, &width, &height, &font);
    return width;
}

size_t previous_character(const char *value, size_t length)
{
    if (!length) return 0;
    --length;
    while (length && (static_cast<unsigned char>(value[length]) & 0xc0) == 0x80) --length;
    return length;
}

bool route_name(const char *name, int x, int y, int width)
{
    char line[136];
    snprintf(line, sizeof(line), "%s", name);
    if (label_width(line) <= width) { font_label(FiraBold_16, line, x, y); return false; }

    size_t split = strlen(line);
    while (split && label_width(line) > width) {
        split = previous_character(line, split);
        line[split] = 0;
    }
    // Prefer a word boundary near the end of the first line.
    size_t word = split;
    while (word > split * 2 / 3 && name[word] != ' ') --word;
    if (word > split * 2 / 3) { split = word; line[split] = 0; }
    font_label(FiraBold_16, line, x, y);
    const char *rest = name + split;
    while (*rest == ' ') ++rest;
    snprintf(line, sizeof(line), "%s", rest);
    if (label_width(line) > width) {
        size_t length = strlen(line);
        while (length) {
            length = previous_character(line, length);
            memcpy(line + length, "...", 4);
            if (label_width(line) <= width) break;
            line[length] = 0;
        }
    }
    font_label(FiraBold_16, line, x, y + 32);
    return true;
}

void route_details(const KomootRoute &route, int x, int y)
{
    char details[96], distance[32], elevation[32];
    if (route.has_distance) snprintf(distance, sizeof(distance), "%.1f km", route.distance_km);
    else snprintf(distance, sizeof(distance), "-- km");
    if (route.has_elevation) snprintf(elevation, sizeof(elevation), "%.0f m", route.elevation_m);
    else snprintf(elevation, sizeof(elevation), "-- m");
    snprintf(details, sizeof(details), "%s    %s", distance, elevation);
    font_label(FiraSans_12, details, x, y);
}

void route_arrow(unsigned index)
{
    auto box = KoRoFoMenu::route_arrow(index);
    button(box, "");
    int x = box.x + box.w / 2, y = box.y + box.h / 2;
    rect(x - 15, y - 2, 28, 4, BLACK);
    for (int step = 0; step < 5; ++step) {
        rect(x + 1 + step * 3, y - 16 + step * 3, 4, 4, BLACK);
        rect(x + 1 + step * 3, y + 12 - step * 3, 4, 4, BLACK);
    }
}

void page_start(const KoRoFoStatus &status, const char *title)
{
    epd_hl_set_all_white(&display);
    status_bar(status);
    distance_bar();
    font_label(FiraBold_20, title, WIDTH / 2, 82, true);
    rect(0, 103, WIDTH, 2, BLACK);
}
}

namespace {
void cross_out(const KoRoFoMenu::Rect &box)
{
    for (int offset = -1; offset <= 1; ++offset) {
        epd_draw_line(box.x + 12 + offset, box.y + 10, box.x + box.w - 12 + offset, box.y + box.h - 10, BLACK, pixels);
        epd_draw_line(box.x + 12 + offset, box.y + box.h - 10, box.x + box.w - 12 + offset, box.y + 10, BLACK, pixels);
    }
}

void draw_menu(const KoRoFoStatus &status)
{
    page_start(status, "KoRoFo");
    button(KoRoFoMenu::save, "Save");
    if (!activity_can_save) cross_out(KoRoFoMenu::save);
    button(KoRoFoMenu::reset, "Reset");
    if (upload_status[0]) font_label(FiraSans_12, upload_status, WIDTH / 2, 255, true);
    rect(108, KoRoFoMenu::menu_divider_y, 324, 2, BLACK);
    button(KoRoFoMenu::komoot, "Komoot");
    if (const LoadedRoute *loaded = loaded_route()) {
        rect(108, KoRoFoMenu::route_top_y, 324, 2, BLACK);
        bool wrapped = route_name(loaded->route.name, 24, 480, 374);
        route_details(loaded->route, 24, wrapped ? 538 : 506);
        button(KoRoFoMenu::route_qr, "QR");
        rect(108, KoRoFoMenu::route_bottom_y, 324, 2, BLACK);
        button(KoRoFoMenu::flip, "Flip", true, loaded->flipped);
        button(KoRoFoMenu::remove, "Remove");
    }
    button(KoRoFoMenu::power_off, "Power Off");
    if (power_off_locked) cross_out(KoRoFoMenu::power_off);
}

bool draw_route_code(const char *id)
{
    constexpr int max_version = 4;
    uint8_t temporary[qrcodegen_BUFFER_LEN_FOR_VERSION(max_version)];
    uint8_t code[qrcodegen_BUFFER_LEN_FOR_VERSION(max_version)];
    char url[96];
    int length = snprintf(url, sizeof(url), "https://www.komoot.com/tour/%s", id);
    if (length < 0 || length >= static_cast<int>(sizeof(url)) ||
        !qrcodegen_encodeText(url, temporary, code, qrcodegen_Ecc_MEDIUM, 1, max_version,
                              qrcodegen_Mask_AUTO, true)) return false;

    // Include a four-module white border so phone cameras can locate the code.
    int size = qrcodegen_getSize(code);
    int scale = 444 / (size + 8);
    int side = (size + 8) * scale;
    int left = (WIDTH - side) / 2 + 4 * scale;
    int top = 246 + (444 - side) / 2 + 4 * scale;
    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size;) {
            if (!qrcodegen_getModule(code, x, y)) { ++x; continue; }
            int start = x++;
            while (x < size && qrcodegen_getModule(code, x, y)) ++x;
            rect(left + start * scale, top + y * scale, (x - start) * scale, scale, BLACK);
        }
    }
    return true;
}
}

void renderer_menu(const KoRoFoStatus &status)
{
    if (!pixels) return;
    draw_menu(status);
    refresh();
}

void renderer_route_qr(const KoRoFoStatus &status)
{
    if (!pixels) return;
    const LoadedRoute *loaded = loaded_route();
    draw_menu(status);
    if (loaded) {
        const auto modal = KoRoFoMenu::qr_modal;
        rect(modal.x, modal.y, modal.w, modal.h, BLACK);
        rect(modal.x + 2, modal.y + 2, modal.w - 4, modal.h - 4, WHITE);
        font_label(FiraBold_20, "Komoot route", WIDTH / 2, 209, true);
        button(KoRoFoMenu::qr_close, "X");
        if (draw_route_code(loaded->route.id))
            font_label(FiraSans_20, "Scan to open in Komoot", WIDTH / 2, 742, true);
        else
            font_label(FiraSans_20, "Could not create QR code", WIDTH / 2, 470, true);
    }
    refresh();
}

void renderer_komoot(const KoRoFoStatus &status, const KomootPage &page, bool loading, bool downloading, const char *download_error)
{
    if (!pixels) return;
    page_start(status, "Komoot Routes");
    if (downloading) {
        label("Downloading route...", 24, 160);
    } else if (download_error && download_error[0]) {
        text(download_error, 24, 160);
        button(KoRoFoMenu::retry, "Retry");
    } else if (loading) {
        label("Loading routes...", 24, 160);
    } else if (page.error[0]) {
        // Use the smaller font for longer messages.
        text(page.error, 24, 160);
        button(KoRoFoMenu::retry, "Retry");
    } else if (!page.count) {
        label("No planned routes found.", 24, 160);
    } else {
        for (unsigned i = 0; i < page.count; ++i) {
            int y = 112 + i * 140;
            route_name(page.routes[i].name, 24, y + 30, 408);
            route_details(page.routes[i], 24, y + 92);
            route_arrow(i);
            if (i + 1 < page.count) rect(WIDTH / 6, y + 124, WIDTH * 2 / 3, 1, BLACK);
        }
    }
    char number[32];
    snprintf(number, sizeof(number), "Page %u", page.page + 1);
    text(number, 24, 795);
    button(KoRoFoMenu::back, "X");
    button(KoRoFoMenu::previous, "<<", !loading && !downloading && !(download_error && download_error[0]) && page.page > 0);
    button(KoRoFoMenu::next, ">>", !loading && !downloading && !(download_error && download_error[0]) && !page.error[0] && page.has_next);
    refresh();
}
