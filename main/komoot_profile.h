#pragma once

#include <cstring>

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

inline const char *komoot_activity_title(const char *sport)
{
    if (!std::strncmp(sport, "mtb", 3) || !std::strncmp(sport, "e_mtb", 5)) return "MTB ride";
    if (!std::strcmp(sport, "racebike") || !std::strcmp(sport, "e_racebike")) return "Road ride";
    if (!std::strcmp(sport, "touringbicycle") || !std::strcmp(sport, "e_touringbicycle") ||
        !std::strcmp(sport, "citybike")) return "Bike ride";
    return "Activity";
}
