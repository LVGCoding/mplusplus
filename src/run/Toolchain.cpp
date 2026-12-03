#include "Toolchain.h"

#include "Process.h"
#include "platform/AppPaths.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace run {
namespace {
bool HasRuntime(const fs::path& dir) {
    std::error_code error;
    return !dir.empty() && fs::exists(dir / "mpp" / "mpp.hpp", error);
}

fs::path CacheRoot() {
#ifdef _WIN32
    if (const char* local = std::getenv("LOCALAPPDATA"); local && *local) {
        return fs::path(local) / "mplusplus";
    }
#endif
    if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg && *xdg) {
        return fs::path(xdg) / "mplusplus";
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
#ifdef __APPLE__
        return fs::path(home) / "Library" / "Caches" / "mplusplus";
#else
        return fs::path(home) / ".cache" / "mplusplus";
#endif
    }
    return fs::temp_directory_path() / "mplusplus-cache";
}

fs::path CompilerSettings() {
    if (const char* config = std::getenv("XDG_CONFIG_HOME"); config && *config) {
        return fs::path(config) / "mplusplus" / "compiler.txt";
    }
#ifdef _WIN32
    if (const char* config = std::getenv("APPDATA"); config && *config) {
        return fs::path(config) / "mplusplus" / "compiler.txt";
    }
#endif
    if (const char* home = std::getenv("HOME"); home && *home) {
#ifdef __APPLE__
        return fs::path(home) / "Library" / "Application Support" / "mplusplus" / "compiler.txt";
#else
        return fs::path(home) / ".config" / "mplusplus" / "compiler.txt";
#endif
    }
    return CacheRoot() / "compiler.txt";
}

// FNV-1a: a hash that stays the same between runs, for cache folder names.
void Hash(std::uint64_t& hash, std::string_view text) {
    for (const unsigned char c : text) {
        hash = (hash ^ c) * 1099511628211ull;
    }
}

std::string ReadFile(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

std::string CacheKey(const Toolchain& toolchain) {
    std::uint64_t hash = 14695981039346656037ull;
    Hash(hash, "runtime-cache-v2");
    Hash(hash, toolchain.compiler);
    Hash(hash, toolchain.version);
    for (const auto& flag : toolchain.CommonFlags()) {
        Hash(hash, flag);
    }
    std::vector<fs::path> headers;
    std::error_code error;
    for (fs::recursive_directory_iterator it(toolchain.includeDir, error), end;
         it != end; it.increment(error)) {
        if (error) {
            break;
        }
        if (it->is_regular_file(error)) {
            headers.push_back(it->path());
        }
    }
    std::sort(headers.begin(), headers.end());
    for (const auto& path : headers) {
        const auto relative = path.lexically_relative(toolchain.includeDir);
        Hash(hash, relative.generic_string());
        // Include Eigen/Boost metadata too: Clang validates every dependency,
        // even when a reinstall or copy only changes a header's timestamp.
        const auto timestamp = fs::last_write_time(path, error).time_since_epoch().count();
        Hash(hash, std::to_string(static_cast<std::int64_t>(timestamp)));
        Hash(hash, std::to_string(fs::file_size(path, error)));
        if (*relative.begin() == "mpp") {
            Hash(hash, ReadFile(path));
        }
    }
    std::ostringstream key;
    key << std::hex << hash;
    return key.str();
}

std::optional<std::string> VersionOf(const std::string& compiler) {
    std::vector<Process::Line> lines;
    Process::ExitStatus status;
    std::string error;
    if (!RunAndCollect({compiler, "--version"}, lines, status, error) || !status.Succeeded() ||
        lines.empty()) {
        return std::nullopt;
    }
    return lines.front().text;
}
}  // namespace

std::vector<std::string> Toolchain::CommonFlags() const {
    return {"-std=c++20", "-O1", "-I" + includeDir.string()};
}

std::vector<std::pair<std::string, std::string>> Toolchain::CompilerEnvironment() const {
#ifdef _WIN32
    const fs::path executable(std::u8string(compiler.begin(), compiler.end()));
    if (executable.is_absolute()) {
        const char* path = std::getenv("PATH");
        const auto bin = executable.parent_path().u8string();
        return {{"PATH", std::string(bin.begin(), bin.end()) + ";" + (path ? path : "")}};
    }
#endif
    return {};
}

fs::path Toolchain::PchHeader() const {
    return cacheDir / "pch" / (cacheKey.empty() ? CacheKey(*this) : cacheKey) / "mpp_pch.hpp";
}

fs::path Toolchain::PchFile() const {
    fs::path file = PchHeader();
    file += isClang ? ".pch" : ".gch";
    return file;
}

std::vector<std::string> Toolchain::PchCommand() const {
    std::vector<std::string> command = {compiler};
    for (auto& flag : CommonFlags()) {
        command.push_back(flag);
    }
    command.insert(command.end(),
                   {"-x", "c++-header", PchHeader().string(), "-o", PchFile().string()});
    return command;
}

std::vector<std::string> Toolchain::CompileCommand(const fs::path& source, const fs::path& output,
                                                   bool usePch) const {
    std::vector<std::string> command = {compiler};
    for (auto& flag : CommonFlags()) {
        command.push_back(flag);
    }
    if (usePch) {
        // GCC finds mpp_pch.hpp.gch next to the header given to -include;
        // clang needs the .pch named explicitly.
        if (isClang) {
            command.insert(command.end(), {"-include-pch", PchFile().string()});
        } else {
            command.insert(command.end(), {"-include", PchHeader().string()});
        }
    }
#ifdef _WIN32
    // MinGW programs otherwise need libstdc++ and friends from the
    // compiler's folder on PATH to start.
    if (!isClang) {
        command.push_back("-static");
    }
#endif
    command.insert(command.end(), {source.string(), "-o", output.string()});
    return command;
}

fs::path FindRuntimeIncludeDir() {
    if (const char* dir = std::getenv("MPP_RUNTIME_INCLUDE_DIR"); dir && HasRuntime(dir)) {
        return dir;
    }
    if (const fs::path beside = app_paths::ResourceDir() / "runtime" / "include"; HasRuntime(beside)) {
        return beside;
    }
#ifdef MPP_RUNTIME_INCLUDE_DIR
    if (HasRuntime(MPP_RUNTIME_INCLUDE_DIR)) {
        return MPP_RUNTIME_INCLUDE_DIR;
    }
#endif
    return {};
}

std::optional<Toolchain> FindToolchain(std::string& error, ToolchainProblem* problem) {
    error.clear();
    if (problem) *problem = ToolchainProblem::None;
    Toolchain toolchain;
    toolchain.includeDir = FindRuntimeIncludeDir();
    if (toolchain.includeDir.empty()) {
        if (problem) *problem = ToolchainProblem::MissingRuntime;
        error = "Couldn't find the M++ runtime (runtime/include). Try rebuilding M++.";
        return std::nullopt;
    }

    std::vector<std::string> candidates;
    if (const char* cxx = std::getenv("CXX"); cxx && *cxx) {
        candidates.push_back(cxx);
    }
    if (const auto selected = ReadFile(CompilerSettings()); !selected.empty()) {
        candidates.push_back(selected);
    }
    candidates.insert(candidates.end(), {"c++", "clang++", "g++"});
#ifdef _WIN32
    // Where MSYS2 and w64devkit usually install, for when they aren't on PATH.
    for (const char* path : {"C:\\msys64\\ucrt64\\bin\\g++.exe",
                             "C:\\msys64\\mingw64\\bin\\g++.exe",
                             "C:\\w64devkit\\bin\\g++.exe",
                             "C:\\raylib\\w64devkit\\bin\\g++.exe"}) {
        std::error_code exists;
        if (fs::exists(path, exists)) {
            candidates.push_back(path);
        }
    }
#endif
    for (const auto& candidate : candidates) {
        if (auto version = VersionOf(candidate)) {
            toolchain.compiler = candidate;
            toolchain.version = *version;
            break;
        }
    }
    if (toolchain.compiler.empty()) {
        if (problem) *problem = ToolchainProblem::MissingCompiler;
#ifdef _WIN32
        error = "Couldn't find a C++ compiler. Install MinGW-w64 g++ (e.g. from MSYS2), or set CXX.";
#else
        error = "Couldn't find a C++ compiler. Install g++ or clang++, or set CXX.";
#endif
        return std::nullopt;
    }
    toolchain.isClang = toolchain.version.find("clang") != std::string::npos;
    toolchain.cacheDir = CacheRoot();
    toolchain.cacheKey = CacheKey(toolchain);
    return toolchain;
}

bool SaveCompiler(const fs::path& compiler, std::string& error) {
    error.clear();
    const auto utf8 = fs::absolute(compiler).u8string();
    const std::string path(utf8.begin(), utf8.end());
    const auto version = VersionOf(path);
    if (!version || (version->find("clang") == std::string::npos &&
                     version->find("g++") == std::string::npos &&
                     version->find("c++") == std::string::npos &&
                     version->find("GCC") == std::string::npos &&
                     version->find("gcc") == std::string::npos)) {
        error = "Select a GCC or Clang C++ compiler (g++ or clang++) with C++20 support.";
        return false;
    }
    // --version alone also accepts C-only drivers and incomplete SDK installs.
    // Verify a C++20 compile and link before remembering the selection.
    const auto probe = fs::temp_directory_path() /
        ("mplusplus-compiler-check-" + std::to_string(
            std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code fsError;
    fs::create_directories(probe, fsError);
    struct Cleanup {
        fs::path path;
        ~Cleanup() { std::error_code ignored; fs::remove_all(path, ignored); }
    } cleanup{probe};
    const auto source = probe / "check.cpp";
    const auto executable = probe / "check.exe";
    {
        std::ofstream file(source);
        file << "#include <concepts>\n#include <format>\n#include <iostream>\n"
                "static_assert(std::integral<int>);\n"
                "int main() { std::cout << std::format(\"{}\", 42); }\n";
        if (fsError || !file) {
            error = "Couldn't create the compiler check. Check that the temporary folder is writable.";
            return false;
        }
    }
    Toolchain selected;
    selected.compiler = path;
    Process process;
    std::vector<Process::Line> lines;
    if (!process.Start({path, "-std=c++20", source.string(), "-o", executable.string()},
                       selected.CompilerEnvironment(), error)) {
        return false;
    }
    while (process.ReadLines(1000, lines)) {}
    if (!process.Wait().Succeeded()) {
        error = "The selected compiler couldn't build a C++20 program. Check its installation and SDK.";
        return false;
    }
    const auto settings = CompilerSettings();
    fs::create_directories(settings.parent_path(), fsError);
    std::ofstream file(settings, std::ios::binary | std::ios::trunc);
    file << path;
    if (fsError || !file) {
        error = "Couldn't save the selected compiler: " + settings.string();
        return false;
    }
    return true;
}

}  // namespace run
