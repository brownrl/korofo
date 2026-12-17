#pragma once

#include <cstdint>
#include <cstddef>
#include <string>

struct ActivityFix {
    double latitude, longitude;
    float elevation;
    int64_t utc_seconds, monotonic_ms;
    bool valid, has_elevation;
};

// The active journal is durable on the TF card. Saved GPX files are immutable.
class ActivityStore {
public:
    explicit ActivityStore(const char *directory, const char *sport = "mtb", const char *name = "MTB Ride");
    bool open();
    void break_segment();
    bool record(const ActivityFix &fix);
    bool reset();
    bool save(std::string &path) const;
    double distance_metres() const { return distance_; }
    size_t point_count() const { return count_; }
    bool can_save() const { return distance_ > 1000.0 && count_ >= 2; }

private:
    std::string directory_;
    std::string sport_;
    std::string name_;
    double distance_ = 0;
    size_t count_ = 0;
    bool new_segment_ = true;
    ActivityFix last_ = {};
    int64_t first_utc_ = 0;
    std::string journal() const;
};
