#include "activity_store.h"
#include "komoot_profile.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr char MAGIC[] = "KRACT01\n";
constexpr size_t HEADER = sizeof(MAGIC) - 1, RECORD = 36;
constexpr double RAD = 0.017453292519943295, EARTH = 6371008.8;
constexpr unsigned SEGMENT = 1, ELEVATION = 2;

double distance(const ActivityFix &a, const ActivityFix &b)
{
    double dlat = (b.latitude - a.latitude) * RAD;
    double dlon = std::remainder(b.longitude - a.longitude, 360.0) * RAD;
    double h = std::sin(dlat / 2) * std::sin(dlat / 2) +
        std::cos(a.latitude * RAD) * std::cos(b.latitude * RAD) *
        std::sin(dlon / 2) * std::sin(dlon / 2);
    return 2 * EARTH * std::asin(std::sqrt(std::clamp(h, 0.0, 1.0)));
}
bool valid(const ActivityFix &p)
{
    return p.valid && std::isfinite(p.latitude) && std::isfinite(p.longitude) &&
        std::fabs(p.latitude) <= 90 && std::fabs(p.longitude) <= 180 &&
        (!p.has_elevation || std::isfinite(p.elevation));
}
uint32_t checksum(const uint8_t *bytes, size_t length)
{
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < length; ++i) hash = (hash ^ bytes[i]) * 16777619u;
    return hash;
}
void encode(const ActivityFix &p, bool segment, uint8_t (&bytes)[RECORD])
{
    uint32_t flags = (segment ? SEGMENT : 0) | (p.has_elevation ? ELEVATION : 0);
    memcpy(bytes, &p.latitude, 8); memcpy(bytes + 8, &p.longitude, 8);
    memcpy(bytes + 16, &p.utc_seconds, 8); memcpy(bytes + 24, &p.elevation, 4);
    memcpy(bytes + 28, &flags, 4);
    uint32_t sum = checksum(bytes, 32);
    memcpy(bytes + 32, &sum, 4);
}
bool decode(const uint8_t (&bytes)[RECORD], ActivityFix &p, bool &segment)
{
    uint32_t flags, sum;
    memcpy(&sum, bytes + 32, 4);
    if (sum != checksum(bytes, 32)) return false;
    memcpy(&p.latitude, bytes, 8); memcpy(&p.longitude, bytes + 8, 8);
    memcpy(&p.utc_seconds, bytes + 16, 8); memcpy(&p.elevation, bytes + 24, 4);
    memcpy(&flags, bytes + 28, 4);
    if (flags & ~(SEGMENT | ELEVATION)) return false;
    segment = flags & SEGMENT; p.has_elevation = flags & ELEVATION; p.valid = true;
    return valid(p);
}
bool header(FILE *file)
{
    char magic[HEADER];
    return fread(magic, 1, HEADER, file) == HEADER && !memcmp(magic, MAGIC, HEADER);
}
bool close_ok(FILE *file, bool ok)
{
    if (fflush(file) != 0) ok = false;
    if (fclose(file) != 0) ok = false;
    return ok;
}
bool utc_string(int64_t seconds, char *out, size_t capacity, const char *format)
{
    if (seconds < 1704067200) return false;
    time_t time = static_cast<time_t>(seconds);
    tm utc = {};
    return gmtime_r(&time, &utc) && strftime(out, capacity, format, &utc) != 0;
}
}

ActivityStore::ActivityStore(const char *directory, const char *sport, const char *name)
    : directory_(directory), sport_(komoot_sport_valid(sport) ? sport : "mtb"),
      name_(komoot_activity_name_valid(name) ? name : "MTB Ride") {}
std::string ActivityStore::journal() const { return directory_ + "/ACTIVE.BIN"; }

bool ActivityStore::open()
{
    if (mkdir(directory_.c_str(), 0775) != 0 && errno != EEXIST) return false;
    FILE *file = fopen(journal().c_str(), "r+b");
    if (!file) return errno == ENOENT && reset();
    if (!header(file)) { fclose(file); return false; }
    double total = 0;
    size_t count = 0;
    int64_t first = 0;
    ActivityFix previous = {};
    long good = HEADER;
    uint8_t bytes[RECORD];
    while (true) {
        size_t n = fread(bytes, 1, RECORD, file);
        if (!n) {
            if (ferror(file)) { fclose(file); return false; }
            break;
        }
        if (n < RECORD) {
            if (ferror(file) || ftruncate(fileno(file), good) != 0) { fclose(file); return false; }
            break;
        }
        ActivityFix current = {};
        bool segment;
        if (!decode(bytes, current, segment)) { fclose(file); return false; }
        if (count && !segment) total += distance(previous, current);
        if (!first && current.utc_seconds >= 1704067200) first = current.utc_seconds;
        previous = current;
        ++count; good += RECORD;
    }
    if (fclose(file) != 0) return false;
    distance_ = total; count_ = count; first_utc_ = first; last_ = previous;
    // Never connect a previous boot to the current GPS fix.
    new_segment_ = true;
    return true;
}

void ActivityStore::break_segment() { new_segment_ = true; }

bool ActivityStore::record(const ActivityFix &fix)
{
    if (!valid(fix)) { break_segment(); return true; }
    bool segment = new_segment_ || !count_;
    double delta = segment ? 0 : distance(last_, fix);
    int64_t elapsed = fix.monotonic_ms - last_.monotonic_ms;
    // A stationary receiver should not start a new segment every 30 seconds.
    if (!segment && delta < 8) return true;
    if (!segment && (elapsed <= 0 || elapsed > 30000 || delta > 250 ||
                     delta * 1000 / elapsed > 35)) {
        // Ignore an out-of-order sample. A large gap starts a new segment.
        if (elapsed <= 0) return true;
        segment = true;
    }
    // Limit stationary GPS noise and card writes.
    if (!segment && elapsed < 2000) return true;
    uint8_t bytes[RECORD];
    encode(fix, segment, bytes);
    FILE *file = fopen(journal().c_str(), "ab");
    if (!file) return false;
    bool ok = fwrite(bytes, 1, RECORD, file) == RECORD;
    if (!close_ok(file, ok)) return false;
    if (!segment) distance_ += delta;
    if (!first_utc_ && fix.utc_seconds >= 1704067200) first_utc_ = fix.utc_seconds;
    last_ = fix; ++count_; new_segment_ = false;
    return true;
}

bool ActivityStore::reset()
{
    FILE *file = fopen(journal().c_str(), "wb");
    if (!file) return false;
    bool ok = fwrite(MAGIC, 1, HEADER, file) == HEADER;
    if (!close_ok(file, ok)) return false;
    distance_ = 0; count_ = 0; first_utc_ = 0; last_ = {}; new_segment_ = true;
    return true;
}

bool ActivityStore::save(std::string &path) const
{
    path.clear();
    if (!can_save()) return false;
    char date[32] = "00000000-000000";
    utc_string(first_utc_, date, sizeof(date), "%Y%m%d-%H%M%S");
    std::string target;
    struct stat info;
    for (unsigned i = 0; i < 1000; ++i) {
        char name[64];
        const char *prefix = komoot_mtb_sport(sport_.c_str()) ? "MTB" : "RIDE";
        snprintf(name, sizeof(name), "/%s-%s-%03u.gpx", prefix, date, i);
        target = directory_ + name;
        if (stat(target.c_str(), &info) != 0 && errno == ENOENT) break;
        target.clear();
    }
    if (target.empty()) return false;
    std::string temporary = directory_ + "/EXPORT.TMP";
    FILE *input = fopen(journal().c_str(), "rb");
    if (!input) return false;
    FILE *output = fopen(temporary.c_str(), "wb");
    if (!output) { fclose(input); return false; }
    const std::string escaped_name = gpx_xml_text(name_);
    bool ok = header(input) && fprintf(output, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<gpx version=\"1.1\" creator=\"KoRoFo\" xmlns=\"http://www.topografix.com/GPX/1/1\">"
        "<trk><name>%s</name><type>%s</type>\n", escaped_name.c_str(), sport_.c_str()) >= 0;
    bool in_segment = false;
    size_t written = 0;
    uint8_t bytes[RECORD];
    while (ok) {
        size_t n = fread(bytes, 1, RECORD, input);
        if (!n) { if (ferror(input)) ok = false; break; }
        ActivityFix p = {};
        bool segment;
        if (n != RECORD || !decode(bytes, p, segment)) { ok = false; break; }
        if (!in_segment || segment) {
            if (in_segment && fputs("</trkseg>\n", output) < 0) { ok = false; break; }
            if (fputs("<trkseg>\n", output) < 0) { ok = false; break; }
            in_segment = true;
        }
        if (fprintf(output, "<trkpt lat=\"%.8f\" lon=\"%.8f\">", p.latitude, p.longitude) < 0) { ok = false; break; }
        if (p.has_elevation && fprintf(output, "<ele>%.1f</ele>", p.elevation) < 0) { ok = false; break; }
        char time[32];
        if (utc_string(p.utc_seconds, time, sizeof(time), "%Y-%m-%dT%H:%M:%SZ") &&
            fprintf(output, "<time>%s</time>", time) < 0) { ok = false; break; }
        if (fputs("</trkpt>\n", output) < 0) { ok = false; break; }
        ++written;
    }
    if (written != count_) ok = false;
    if (ok && fputs("</trkseg>\n</trk></gpx>\n", output) < 0) ok = false;
    fclose(input);
    ok = close_ok(output, ok);
    if (!ok || rename(temporary.c_str(), target.c_str()) != 0) { unlink(temporary.c_str()); return false; }
    path = target;
    return true;
}
