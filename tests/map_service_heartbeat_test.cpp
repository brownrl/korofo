#include "../main/map_service_heartbeat.h"

#include <cassert>
#include <cstdint>

int main()
{
    MapServiceHeartbeat heartbeat;
    assert(heartbeat.due(0));
    heartbeat.record_request(1000);
    assert(!heartbeat.due(60999));
    assert(heartbeat.due(61000));
    // A normal map request also counts as activity.
    heartbeat.record_request(45000);
    assert(!heartbeat.due(61000));
    assert(heartbeat.due(105000));

    MapServiceHeartbeat rollover;
    const uint32_t start = UINT32_MAX - 10000;
    rollover.record_request(start);
    assert(!rollover.due(start + 59999));
    assert(rollover.due(start + 60000));
}
