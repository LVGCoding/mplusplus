#pragma once

#include <filesystem>

namespace app_paths {
std::filesystem::path ExecutableDir();
// Contents/Resources in a macOS bundle, otherwise beside the executable.
std::filesystem::path ResourceDir();
}  // namespace app_paths
