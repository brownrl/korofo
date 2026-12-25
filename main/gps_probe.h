#pragma once

#include <cstdint>
#include <cstring>

inline int gps_hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

inline bool gps_nmea_checksum_valid(const char *line)
{
    if (!line || line[0] != '$') return false;
    const char *star = std::strchr(line, '*');
    if (!star || std::strlen(star) != 3) return false;
    const int high = gps_hex_digit(star[1]), low = gps_hex_digit(star[2]);
    if (high < 0 || low < 0) return false;
    unsigned checksum = 0;
    for (const char *p = line + 1; p < star; ++p) checksum ^= static_cast<unsigned char>(*p);
    return checksum == static_cast<unsigned>((high << 4) | low);
}

struct GpsBaudProbe {
    int baud = 38400;
    int64_t next_probe_us;
    bool locked = false;

    explicit GpsBaudProbe(int64_t start_us) : next_probe_us(start_us + 5000000) {}

    bool advance(int64_t now_us)
    {
        if (locked || now_us < next_probe_us) return false;
        baud = baud == 38400 ? 9600 : 38400;
        next_probe_us = now_us + 5000000;
        return true;
    }
};
