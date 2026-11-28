// Crash reports: named for the product, listed newest first, only the newest few kept.
#include <catch2/catch_test_macros.hpp>
#include "CrashReports.h"
#include <chrono>
#include <fstream>

using namespace ooidget_ui::crash;
namespace fs = std::filesystem;

TEST_CASE("crash reports: a name says the product, its version and when", "[crash]")
{
    const auto name = reportName("App", "1.2.3", 2026, 11, 4, 9, 5, 7);
    CHECK(name.rfind("App-1.2.3-20261104-090507.", 0) == 0);
}

TEST_CASE("crash reports: newest first, the newest few kept, other files left alone", "[crash]")
{
    const auto dir = fs::temp_directory_path() / ("ooidget-crash-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    const auto now = fs::file_time_type::clock::now();
    for (int i = 0; i < 7; ++i) {
        const auto p = dir / reportName("App", "1", 2026, 1, 1, 0, 0, i);
        std::ofstream(p) << "x";
        fs::last_write_time(p, now + std::chrono::seconds(i));
    }
    std::ofstream(dir / "notes.txt") << "keep";
    auto all = reports(dir);
    REQUIRE(all.size() == 7);
    CHECK(all.front().filename() == fs::path(reportName("App", "1", 2026, 1, 1, 0, 0, 6)));
    prune(dir);
    all = reports(dir);
    REQUIRE(all.size() == 5);
    CHECK(all.back().filename() == fs::path(reportName("App", "1", 2026, 1, 1, 0, 0, 2)));
    CHECK(fs::exists(dir / "notes.txt"));
    std::error_code e;
    fs::remove_all(dir, e);
}

TEST_CASE("crash reports: a folder that isn't there has none", "[crash]") { CHECK(reports(fs::temp_directory_path() / "ooidget-crash-not-there").empty()); }
