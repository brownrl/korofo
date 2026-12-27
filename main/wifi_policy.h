#pragma once

namespace KoRoFoWifi {
constexpr unsigned initial_retry_ms = 5000;
constexpr unsigned maximum_retry_ms = 120000;
constexpr unsigned next_retry_ms(unsigned current)
{
    return current >= maximum_retry_ms / 2 ? maximum_retry_ms : current * 2;
}
}
