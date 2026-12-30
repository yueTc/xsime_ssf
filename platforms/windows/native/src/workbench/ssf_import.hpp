#pragma once
#include <filesystem>
#include <string>

namespace rimes::windows::workbench {
// Returns the package digest after both orientations have been validated and saved.
std::string ImportSsf(const std::filesystem::path& file);
}
