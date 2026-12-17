#pragma once

#include <cstring>
#include <string>

// Komoot can add sport codes over time. Accept URL-safe lowercase codes.
inline bool komoot_sport_valid(const char *sport)
{
    if (!sport || !*sport || std::strlen(sport) >= 32) return false;
    for (const char *p = sport; *p; ++p)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_')) return false;
    return true;
}

inline bool komoot_visibility_valid(const char *value)
{
    return value && (!std::strcmp(value, "public") || !std::strcmp(value, "private") || !std::strcmp(value, "friends"));
}

constexpr size_t KOMOOT_ACTIVITY_NAME_SIZE = 96;

inline bool komoot_activity_name_valid(const char *name)
{
    if (!name || !*name || std::strlen(name) >= KOMOOT_ACTIVITY_NAME_SIZE) return false;
    for (const unsigned char *p = reinterpret_cast<const unsigned char *>(name); *p; ++p)
        if (*p < 0x20 || *p == 0x7f) return false;
    return true;
}

inline bool komoot_mtb_sport(const char *sport)
{
    return sport && (!std::strncmp(sport, "mtb", 3) || !std::strncmp(sport, "e_mtb", 5));
}

inline std::string gpx_xml_text(const std::string &text)
{
    std::string out;
    for (char c : text) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&apos;"; break;
            default: out += c;
        }
    }
    return out;
}
