#pragma once

#include <cstdint>

class MapServiceHeartbeat {
public:
    static constexpr uint32_t interval_ms = 60000;

    bool due(uint32_t now) const
    {
        return !started || static_cast<uint32_t>(now - last_request) >= interval_ms;
    }

    void record_request(uint32_t now)
    {
        started = true;
        last_request = now;
    }

private:
    bool started = false;
    uint32_t last_request = 0;
};
