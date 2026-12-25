#pragma once

#include <cstdint>
#include <ctime>

inline int64_t clock_utc_seconds(int year, int month, int day, int hour, int minute, int second)
{
    auto leap = [](int y) { return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0); };
    const int month_days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (year < 2024 || year > 2099 || month < 1 || month > 12 || day < 1 ||
        hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 60) return -1;
    if (day > month_days[month-1] + (month == 2 && leap(year))) return -1;
    int64_t days = 0;
    for (int y = 1970; y < year; ++y) days += leap(y) ? 366 : 365;
    for (int m = 1; m < month; ++m) days += month_days[m-1] + (m == 2 && leap(year));
    days += day - 1;
    return days * 86400 + hour * 3600 + minute * 60 + second;
}

inline bool clock_needs_update(int64_t current, int64_t received)
{
    return received > 1704067200 && (current < received - 2 || current > received + 2);
}

// PCF8563 registers 0x02 through 0x08, stored in UTC as packed BCD.
inline bool clock_rtc_registers(std::time_t timestamp, uint8_t (&registers)[7])
{
    std::tm utc = {};
    if (!gmtime_r(&timestamp, &utc) || utc.tm_year + 1900 < 2024 || utc.tm_year + 1900 > 2099)
        return false;
    auto bcd = [](int value) -> uint8_t { return ((value / 10) << 4) | (value % 10); };
    registers[0] = bcd(utc.tm_sec);
    registers[1] = bcd(utc.tm_min);
    registers[2] = bcd(utc.tm_hour);
    registers[3] = bcd(utc.tm_mday);
    registers[4] = utc.tm_wday;
    registers[5] = bcd(utc.tm_mon + 1);
    registers[6] = bcd(utc.tm_year + 1900 - 2000);
    return true;
}
