#include "../main/activity_upload_status.h"

#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace fs = std::filesystem;

std::string read_file(const fs::path &path)
{
    std::ifstream file(path);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

int main()
{
    auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    fs::path root = fs::temp_directory_path() / ("korofo-status-" + std::to_string(stamp));
    assert(fs::create_directory(root));
    fs::path gpx = root / "ride.gpx";
    fs::path uploaded = root / "ride.uploaded", error = root / "ride.error";
    std::ofstream(gpx) << "original GPX";
    assert(activity_write_upload_status(gpx.c_str(), false, false, "Wi-Fi offline", "TLS detail"));
    assert(read_file(error) == "Wi-Fi offline\nTLS detail\n");
    assert(!fs::exists(uploaded));
    assert(activity_write_upload_status(gpx.c_str(), true, false, "Privacy failed", "Tour 123"));
    assert(read_file(uploaded) == "Privacy failed\nTour 123\n");
    assert(read_file(error) == "Privacy failed\nTour 123\n");
    assert(activity_write_upload_status(gpx.c_str(), true, true, "Verified", "Tour 123"));
    assert(read_file(uploaded) == "Verified\nTour 123\n");
    assert(!fs::exists(error));
    assert(read_file(gpx) == "original GPX");
    assert(!activity_write_upload_status((root / "bad.bin").c_str(), false, false, "Error", nullptr));
    assert(!activity_write_upload_status((root / "missing" / "ride.gpx").c_str(), false, false, "Error", nullptr));
    assert(!fs::exists(root / "ride.uploaded.tmp"));
    fs::remove_all(root);
}
