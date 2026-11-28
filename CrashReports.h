// ooidget_ui::crash - a report written on this computer when an app crashes; nothing is sent anywhere. A minidump on
// Windows; elsewhere a text report, the signal and the stack. The newest few are kept.
#pragma once
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace ooidget_ui::crash {

// From here on a crash leaves a report in folder (made if need be), named <product>-<version>-<date>-<time>.
void install(const std::filesystem::path& folder, const std::string& product, const std::string& version);

// The reports in a folder, newest first.
std::vector<std::filesystem::path> reports(const std::filesystem::path& folder);

// All but the newest keep removed.
void prune(const std::filesystem::path& folder, size_t keep = 5);

// A report's file name.
std::string reportName(const std::string& product, const std::string& version, int year, int month, int day, int hour, int minute, int second);

}
