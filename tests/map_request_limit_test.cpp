#include "../main/map_request_limit.h"

#include <cassert>
#include <cstdint>

int main()
{
    MapRequestLimit limit;
    for (uint32_t time = 0; time < 50000; time += 5000) {
        assert(limit.can_request(time));
        limit.record_request(time);
    }
    assert(!limit.can_request(50000));
    assert(!limit.can_request(59999));
    assert(limit.can_request(60000));
    limit.record_request(60000);
    assert(!limit.can_request(64999));
    assert(limit.can_request(65000));

    MapRequestLimit rollover;
    const uint32_t start = UINT32_MAX - 20000;
    for (uint32_t offset = 0; offset < 50000; offset += 5000) {
        rollover.record_request(start + offset);
    }
    assert(!rollover.can_request(start + 59999));
    assert(rollover.can_request(start + 60000));
}
