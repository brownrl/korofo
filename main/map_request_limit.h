#pragma once

#include <stdint.h>

class MapRequestLimit {
public:
    bool can_request(uint32_t now) const
    {
        return count < capacity || static_cast<uint32_t>(now - times[next]) >= window_ms;
    }

    void record_request(uint32_t now)
    {
        times[next] = now;
        next = (next + 1) % capacity;
        if (count < capacity) count++;
    }

private:
    static constexpr unsigned capacity = 10;
    static constexpr uint32_t window_ms = 60000;
    uint32_t times[capacity] = {};
    unsigned next = 0;
    unsigned count = 0;
};
