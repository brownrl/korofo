#include "gpx_overlay.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string_view>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

namespace {
constexpr double RAD = 0.017453292519943295;
constexpr double EARTH = 6371008.8;
constexpr double SPACING = 50.0;
constexpr double DIRECTION_WINDOW = 10.0;
constexpr size_t MAX_CHEVRONS = 65536;

struct Position { double lat, lon; };

void *resize(void *memory, size_t bytes)
{
#ifdef ESP_PLATFORM
    return heap_caps_realloc(memory, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return std::realloc(memory, bytes);
#endif
}

bool space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool name_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '_' || c == ':' || c == '-' || c == '.';
}
std::string_view local_name(std::string_view name)
{
    size_t colon = name.rfind(':');
    return colon == name.npos ? name : name.substr(colon + 1);
}
bool number(std::string_view value, double &out)
{
    if (value.empty() || value.size() >= 48) return false;
    char buffer[48];
    memcpy(buffer, value.data(), value.size());
    buffer[value.size()] = 0;
    char *end = nullptr;
    out = strtod(buffer, &end);
    return end == buffer + value.size() && std::isfinite(out);
}

double distance(Position a, Position b)
{
    double dlat = (b.lat - a.lat) * RAD;
    double dlon = std::remainder(b.lon - a.lon, 360.0) * RAD;
    double h = std::sin(dlat / 2) * std::sin(dlat / 2) +
        std::cos(a.lat * RAD) * std::cos(b.lat * RAD) * std::sin(dlon / 2) * std::sin(dlon / 2);
    return 2 * EARTH * std::asin(std::sqrt(std::clamp(h, 0.0, 1.0)));
}
double bearing(Position a, Position b)
{
    double dlon = std::remainder(b.lon - a.lon, 360.0) * RAD;
    double x = std::sin(dlon) * std::cos(b.lat * RAD);
    double y = std::cos(a.lat * RAD) * std::sin(b.lat * RAD) -
        std::sin(a.lat * RAD) * std::cos(b.lat * RAD) * std::cos(dlon);
    double angle = std::atan2(x, y) / RAD;
    return std::fmod(angle + 360.0, 360.0);
}
Position advance(Position a, double direction, double metres)
{
    double lat = a.lat * RAD, lon = a.lon * RAD;
    double theta = direction * RAD, d = metres / EARTH;
    double next_lat = std::asin(std::clamp(std::sin(lat) * std::cos(d) +
        std::cos(lat) * std::sin(d) * std::cos(theta), -1.0, 1.0));
    double next_lon = lon + std::atan2(std::sin(theta) * std::sin(d) * std::cos(lat),
        std::cos(d) - std::sin(lat) * std::sin(next_lat));
    return {next_lat / RAD, std::remainder(next_lon / RAD, 360.0)};
}

struct Builder {
    GpxOverlay &overlay;
    size_t capacity = 0;
    size_t legs = 0;
    bool previous_valid = false;
    Position previous = {};
    // Sample the track 10 m before and after each arrow to estimate its direction.
    enum class Event { Before, Arrow, After };
    Event event = Event::Before;
    double remaining = SPACING - DIRECTION_WINDOW;
    Position before = {};
    size_t pending = SIZE_MAX;
    GpxOverlayResult result = GpxOverlayResult::Ok;

    void finish_direction(Position after)
    {
        if (pending == SIZE_MAX) return;
        if (distance(before, after) >= 2.0)
            overlay.items[pending].bearing = static_cast<float>(bearing(before, after));
        pending = SIZE_MAX;
    }
    void break_segment()
    {
        if (previous_valid) finish_direction(previous);
        previous_valid = false;
        event = Event::Before;
        remaining = SPACING - DIRECTION_WINDOW;
    }
    void point(Position p)
    {
        if (!previous_valid) { previous = p; previous_valid = true; return; }
        double length = distance(previous, p);
        if (length > 0) {
            ++legs;
            if (!overlay.has_endpoints) {
                overlay.start = {previous.lat, previous.lon};
                overlay.has_endpoints = true;
            }
            overlay.end = {p.lat, p.lon};
            double direction = bearing(previous, p);
            double offset = remaining;
            while (offset <= length) {
                Position at = advance(previous, direction, offset);
                if (event == Event::Before) {
                    before = at;
                    event = Event::Arrow;
                    offset += DIRECTION_WINDOW;
                } else if (event == Event::Arrow) {
                    if (overlay.count == MAX_CHEVRONS) { result = GpxOverlayResult::TooLong; return; }
                    if (overlay.count == capacity) {
                        size_t next = capacity ? std::min(capacity * 2, MAX_CHEVRONS) : 64;
                        auto memory = static_cast<GpxChevron *>(resize(overlay.items, next * sizeof(GpxChevron)));
                        if (!memory) { result = GpxOverlayResult::NoMemory; return; }
                        overlay.items = memory;
                        capacity = next;
                    }
                    pending = overlay.count;
                    overlay.items[overlay.count++] = {at.lat, at.lon, static_cast<float>(direction)};
                    event = Event::After;
                    offset += DIRECTION_WINDOW;
                } else {
                    finish_direction(at);
                    event = Event::Before;
                    offset += SPACING - 2 * DIRECTION_WINDOW;
                }
            }
            remaining = offset - length;
        }
        previous = p;
    }
};

// Read the XML without building a DOM. Only direct GPX track or route points
// are used, so extension elements and waypoints cannot add spurious arrows.
GpxOverlayResult parse(std::string_view xml, bool track, Builder &builder)
{
    std::string_view stack[64];
    size_t depth = 0, pos = 0;
    bool root_seen = false;
    while ((pos = xml.find('<', pos)) != xml.npos) {
        if (xml.substr(pos, 4) == "<!--") {
            size_t end = xml.find("-->", pos + 4);
            if (end == xml.npos) return GpxOverlayResult::Invalid;
            pos = end + 3; continue;
        }
        if (xml.substr(pos, 9) == "<![CDATA[") {
            size_t end = xml.find("]]>", pos + 9);
            if (end == xml.npos) return GpxOverlayResult::Invalid;
            pos = end + 3; continue;
        }
        if (xml.substr(pos, 2) == "<?") {
            size_t end = xml.find("?>", pos + 2);
            if (end == xml.npos) return GpxOverlayResult::Invalid;
            pos = end + 2; continue;
        }
        if (xml.substr(pos, 2) == "<!") return GpxOverlayResult::Invalid;
        size_t i = pos + 1;
        bool closing = i < xml.size() && xml[i] == '/';
        if (closing) ++i;
        size_t start = i;
        while (i < xml.size() && name_char(xml[i])) ++i;
        if (i == start) return GpxOverlayResult::Invalid;
        auto name = xml.substr(start, i - start);
        if (closing) {
            while (i < xml.size() && space(xml[i])) ++i;
            if (i == xml.size() || xml[i] != '>' || !depth || stack[depth - 1] != name)
                return GpxOverlayResult::Invalid;
            --depth;
            pos = i + 1; continue;
        }
        if (!depth) {
            if (root_seen || local_name(name) != "gpx") return GpxOverlayResult::Invalid;
            root_seen = true;
        }
        bool point = track
            ? depth == 3 && local_name(stack[1]) == "trk" && local_name(stack[2]) == "trkseg" && local_name(name) == "trkpt"
            : depth == 2 && local_name(stack[1]) == "rte" && local_name(name) == "rtept";
        bool segment = track
            ? depth == 2 && local_name(stack[1]) == "trk" && local_name(name) == "trkseg"
            : depth == 1 && local_name(name) == "rte";
        if (segment) builder.break_segment();
        double lat = 0, lon = 0;
        bool has_lat = false, has_lon = false, empty = false;
        while (true) {
            while (i < xml.size() && space(xml[i])) ++i;
            if (i == xml.size()) return GpxOverlayResult::Invalid;
            if (xml[i] == '>') { ++i; break; }
            if (xml[i] == '/' && i + 1 < xml.size() && xml[i + 1] == '>') {
                empty = true; i += 2; break;
            }
            start = i;
            while (i < xml.size() && name_char(xml[i])) ++i;
            if (i == start) return GpxOverlayResult::Invalid;
            auto attr = xml.substr(start, i - start);
            while (i < xml.size() && space(xml[i])) ++i;
            if (i == xml.size() || xml[i++] != '=') return GpxOverlayResult::Invalid;
            while (i < xml.size() && space(xml[i])) ++i;
            if (i == xml.size() || (xml[i] != '\'' && xml[i] != '"')) return GpxOverlayResult::Invalid;
            char quote = xml[i++];
            start = i;
            while (i < xml.size() && xml[i] != quote) ++i;
            if (i == xml.size()) return GpxOverlayResult::Invalid;
            auto value = xml.substr(start, i - start);
            ++i;
            if (point && attr == "lat") has_lat = number(value, lat) && std::fabs(lat) <= 90;
            if (point && attr == "lon") has_lon = number(value, lon) && std::fabs(lon) <= 180;
        }
        if (point) {
            if (has_lat && has_lon) builder.point({lat, lon});
            else builder.break_segment();
            if (builder.result != GpxOverlayResult::Ok) return builder.result;
        }
        if (!empty) {
            if (depth == 64) return GpxOverlayResult::Invalid;
            stack[depth++] = name;
        }
        pos = i;
    }
    if (!root_seen || depth) return GpxOverlayResult::Invalid;
    builder.break_segment();
    return GpxOverlayResult::Ok;
}
}

void gpx_overlay_free(GpxOverlay &overlay)
{
    std::free(overlay.items);
    overlay = {};
}

GpxOverlayResult gpx_overlay_build(const char *gpx, size_t size, GpxOverlay &output)
{
    gpx_overlay_free(output);
    if (!gpx || !size) return GpxOverlayResult::Invalid;
    for (bool track : {true, false}) {
        Builder builder{output};
        auto result = parse({gpx, size}, track, builder);
        if (result != GpxOverlayResult::Ok) { gpx_overlay_free(output); return result; }
        if (builder.legs) return GpxOverlayResult::Ok;
        gpx_overlay_free(output);
    }
    return GpxOverlayResult::NoTrack;
}

double gpx_chevron_screen_angle(double direction, double heading, bool flipped)
{
    double angle = std::fmod(direction - heading + (flipped ? 180.0 : 0.0), 360.0);
    return angle < 0 ? angle + 360.0 : angle;
}
