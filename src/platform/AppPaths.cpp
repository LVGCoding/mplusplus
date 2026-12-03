#include "AppPaths.h"

#include <cstdint>
#include <string>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace app_paths {
fs::path ExecutableDir() {
#if defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> buffer(size);
    if (_NSGetExecutablePath(buffer.data(), &size) == 0) {
        return fs::path(buffer.data()).parent_path();
    }
#elif defined(_WIN32)
    std::wstring buffer(32768, L'\0');
    const DWORD size = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (size > 0 && size < buffer.size()) {
        buffer.resize(size);
        return fs::path(buffer).parent_path();
    }
#elif defined(__linux__)
    std::error_code error;
    const auto self = fs::read_symlink("/proc/self/exe", error);
    if (!error) {
        return self.parent_path();
    }
#endif
    return {};
}

fs::path ResourceDir() {
    const auto executable = ExecutableDir();
#ifdef __APPLE__
    const auto resources = executable.parent_path() / "Resources";
    std::error_code error;
    if (executable.filename() == "MacOS" && fs::is_directory(resources, error)) {
        return resources;
    }
#endif
    return executable;
}
}  // namespace app_paths
