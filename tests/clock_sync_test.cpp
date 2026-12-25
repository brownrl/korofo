#include "../main/clock_sync.h"
#include <cassert>

int main()
{
    const auto now = clock_utc_seconds(2026, 12, 24, 12, 0, 0);
    assert(now == 1798113600);
    assert(clock_needs_update(1704067200, now));
    assert(clock_needs_update(now + 3600, now));
    assert(!clock_needs_update(now + 2, now));
    assert(!clock_needs_update(now, -1));
    assert(clock_utc_seconds(2024, 2, 29, 0, 0, 0) > 0);
    assert(clock_utc_seconds(2025, 2, 29, 0, 0, 0) == -1);
    assert(clock_utc_seconds(2026, 13, 1, 0, 0, 0) == -1);
    assert(clock_utc_seconds(2026, 12, 24, 24, 0, 0) == -1);
    uint8_t registers[7] = {};
    assert(clock_rtc_registers(now, registers));
    const uint8_t expected[] = {0x00, 0x00, 0x12, 0x24, 0x04, 0x12, 0x26};
    for (unsigned i = 0; i < 7; ++i) assert(registers[i] == expected[i]);
    assert(!clock_rtc_registers(0, registers));
}
