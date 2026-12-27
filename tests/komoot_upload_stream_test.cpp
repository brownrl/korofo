#include "../main/komoot_upload_stream.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <string>

int main()
{
    assert(komoot_distance_matches(40868, 40840));
    assert(!komoot_distance_matches(18000, 40840));
    assert(!komoot_distance_matches(0, 40840));
    std::string file(275666, 'x'), wire;
    size_t cursor = 0, sent = 0;
    auto file_read = [&](char *buffer, size_t capacity) {
        size_t count = std::min(capacity, file.size() - cursor);
        memcpy(buffer, file.data() + cursor, count);
        cursor += count;
        return count;
    };
    auto short_write = [&](const char *buffer, size_t count) {
        count = std::min(count, size_t(137));
        wire.append(buffer, count);
        return static_cast<int>(count);
    };
    assert(komoot_send_upload(file.size(), sent, file_read, short_write));
    assert(sent == file.size() && wire == file);
    cursor = 0;
    size_t written = 0;
    assert(!komoot_send_upload(file.size(), sent, file_read, [&](const char *, size_t count) {
        if (written >= 5000) return 0;
        written += count;
        return static_cast<int>(count);
    }));
    assert(sent == written && sent < file.size());
    // Include a tour ID after the old 4 KB response boundary.
    const std::string source = "{\"extra\":\"" + std::string(12000, 'x') + "\",\"id\":1234567890}";
    size_t position = 0;
    std::string received;
    auto read = [&](char *buffer, size_t capacity) {
        size_t count = std::min(capacity, source.size() - position);
        memcpy(buffer, source.data() + position, count);
        position += count;
        return static_cast<int>(count);
    };
    auto append = [&](const char *data, size_t size) { received.append(data, size); return true; };
    assert(komoot_read_upload_response(read, append, [] { return true; }));
    assert(received == source);

    position = 0;
    assert(!komoot_read_upload_response(read, [](const char *, size_t) { return false; }, [] { return true; }));
    position = 0;
    assert(!komoot_read_upload_response(read, append, [] { return false; }));
    assert(!komoot_read_upload_response([](char *, size_t) { return -1; }, append, [] { return true; }));
}
