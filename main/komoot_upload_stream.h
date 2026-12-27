#pragma once

#include <cstddef>
#include <algorithm>
#include <cmath>

// Stream the declared file length, handling partial socket writes.
template <typename Read, typename Write>
bool komoot_send_upload(size_t length, size_t &sent, Read read, Write write)
{
    char buffer[1024];
    sent = 0;
    while (sent < length) {
        size_t count = read(buffer, std::min(sizeof(buffer), length - sent));
        if (!count || count > std::min(sizeof(buffer), length - sent)) return false;
        size_t offset = 0;
        while (offset < count) {
            int written = write(buffer + offset, count - offset);
            if (written <= 0 || static_cast<size_t>(written) > count - offset) return false;
            offset += written;
            sent += written;
        }
    }
    return true;
}

// Komoot and the recorder can calculate slightly different distances.
inline bool komoot_distance_matches(double reported, double recorded)
{
    return std::isfinite(reported) && std::isfinite(recorded) && recorded > 0 && reported > 0 &&
        std::abs(reported - recorded) <= std::max(100.0, recorded * 0.10);
}

// Read the entire response, including bodies larger than the HTTP buffer.
template <typename Read, typename Append, typename Complete>
bool komoot_read_upload_response(Read read, Append append, Complete complete)
{
    char buffer[1024];
    while (true) {
        int count = read(buffer, sizeof(buffer));
        if (count < 0 || count > static_cast<int>(sizeof(buffer))) return false;
        if (!count) return complete();
        if (!append(buffer, static_cast<size_t>(count))) return false;
    }
}
