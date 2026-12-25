#include "../main/activity_store.h"
#include "../main/komoot_profile.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <unistd.h>

namespace {
ActivityFix fix(double metres, int64_t ms)
{
    return {0, metres / 6371008.8 * 57.29577951308232, 23.5f, 1797470000, ms, true, true};
}
std::string read(const std::string &path)
{
    std::ifstream in(path);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
}

int main()
{
    assert(komoot_sport_valid("racebike") && komoot_sport_valid("e_mtb_easy"));
    assert(!komoot_sport_valid("mtb&status=public") && !komoot_sport_valid(""));
    assert(komoot_visibility_valid("public") && komoot_visibility_valid("private") &&
           komoot_visibility_valid("friends") && !komoot_visibility_valid("unknown"));
    assert(komoot_mtb_sport("mtb") && komoot_mtb_sport("e_mtb_easy") && !komoot_mtb_sport("racebike"));
    assert(komoot_activity_name_valid("Trail & Gravel <Ride>"));
    assert(!komoot_activity_name_valid("") && !komoot_activity_name_valid("Bad\nName"));
    assert(gpx_xml_text("Trail & Gravel <Ride> \"'") == "Trail &amp; Gravel &lt;Ride&gt; &quot;&apos;");
    char temporary[] = "/tmp/korofo-activity-XXXXXX";
    assert(mkdtemp(temporary));
    std::string dir = std::string(temporary) + "/ACTIVITIES";
    ActivityStore store(dir.c_str());
    assert(store.open() && !store.can_save());
    assert(store.record(fix(0, 1000)));
    assert(store.record(fix(2, 3000))); // GPS noise
    assert(store.point_count() == 1);
    for (int i = 1; i <= 100; ++i) assert(store.record(fix(i * 10, 1000 + i * 2000)));
    assert(std::fabs(store.distance_metres() - 1000) < 0.001);
    // Floating point distance may be infinitesimally above 1000.
    assert(store.record(fix(1010, 203000)) && store.can_save());
    store.break_segment();
    assert(store.record(fix(5000, 205000)));
    assert(store.record(fix(5010, 207000)));
    assert(std::fabs(store.distance_metres() - 1020) < 0.001);
    size_t before_idle = store.point_count();
    assert(store.record(fix(5011, 300000)) && store.point_count() == before_idle);
    std::string first, second;
    assert(store.save(first));
    auto xml = read(first);
    assert(xml.find("<name>MTB Ride</name>") != std::string::npos);
    assert(xml.find("<type>mtb</type>") != std::string::npos);
    // Even older journal entries with GPS altitude must export without elevation.
    assert(xml.find("<ele") == std::string::npos);
    assert(xml.find("<time>") != std::string::npos);
    assert(xml.find("</trkseg>\n<trkseg>") != std::string::npos);
    assert(store.save(second) && first != second);

    // A reboot recovers the journal and does not connect to a new location.
    ActivityStore recovered(dir.c_str());
    assert(recovered.open() && recovered.can_save());
    assert(recovered.record(fix(9000, 1000)));
    assert(std::fabs(recovered.distance_metres() - 1020) < 0.001);
    // A partial final record is removed during recovery.
    std::string journal = dir + "/ACTIVE.BIN";
    FILE *tail = fopen(journal.c_str(), "ab");
    assert(tail && fwrite("bad", 1, 3, tail) == 3 && fclose(tail) == 0);
    ActivityStore repaired(dir.c_str());
    assert(repaired.open() && repaired.can_save());
    assert(repaired.reset() && !repaired.can_save() && repaired.point_count() == 0);
    assert(read(first) == xml);
    ActivityStore fresh(dir.c_str());
    assert(fresh.open() && fresh.point_count() == 0 && fresh.distance_metres() == 0);
    assert(read(first) == xml); // Clearing the active ride never removes saved rides.
    assert(!repaired.save(second));
    ActivityStore road(dir.c_str(), "racebike", "Road & Gravel <Ride>");
    assert(road.open());
    for (int i = 0; i <= 101; ++i) assert(road.record(fix(i * 10, 1000 + i * 2000)));
    std::string road_path;
    assert(road.save(road_path));
    auto road_xml = read(road_path);
    assert(road_xml.find("<name>Road &amp; Gravel &lt;Ride&gt;</name>") != std::string::npos);
    assert(road_xml.find("<type>racebike</type>") != std::string::npos);
    unlink(road_path.c_str());
    unlink(first.c_str());
    // second is cleared by the rejected save, so remove the second export by its known name.
    std::string second_path = first;
    second_path.replace(second_path.size() - 7, 3, "001");
    unlink(second_path.c_str());
    unlink(journal.c_str()); rmdir(dir.c_str()); rmdir(temporary);
}
