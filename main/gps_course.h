#pragma once

#include <cmath>
#include <cstdlib>

// NMEA RMC reports speed in knots and course over ground in degrees.
inline bool gps_course_from_rmc(bool active, const char *speed_text, const char *course_text, double &course)
{
    if (!active || !speed_text || !course_text || !*speed_text || !*course_text) return false;
    char *speed_end = nullptr, *course_end = nullptr;
    double knots = std::strtod(speed_text, &speed_end);
    double degrees = std::strtod(course_text, &course_end);
    if (*speed_end || *course_end || !std::isfinite(knots) || !std::isfinite(degrees) ||
        knots < 3.0 || knots > 200.0 || degrees < 0 || degrees > 360) return false;
    course = degrees == 360 ? 0 : degrees;
    return true;
}
