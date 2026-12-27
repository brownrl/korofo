#pragma once

#include <cstdint>

namespace KoRoFoPower {
constexpr int64_t battery_interval_us = 60000000;
constexpr int64_t usb_interval_us = 2000000;

constexpr bool poll_due(int64_t now, int64_t last, int64_t interval)
{
    return last < 0 || now - last >= interval;
}
}
