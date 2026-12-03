#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace run {

enum class ToolchainProblem { None, MissingRuntime, MissingCompiler };

// The C++ compiler and runtime headers used to build M++ programs.
struct Toolchain {
    // The compiler, as given or found on PATH.
    std::string compiler;
    // First line of `compiler --version`.
    std::string version;
    bool isClang = false;
    // Holds mpp/, Eigen/ and boost/.
    std::filesystem::path includeDir;
    // Where precompiled headers are kept between runs.
    std::filesystem::path cacheDir;
    // Snapshot of compiler, flags and runtime headers taken at discovery, so
    // a build uses one cache identity even if files change while compiling.
    std::string cacheKey;

    // Flags every compile uses; the precompiled header must match them.
    std::vector<std::string> CommonFlags() const;
    std::vector<std::pair<std::string, std::string>> CompilerEnvironment() const;

    // The precompiled runtime header for this compiler and runtime: the
    // header to pass with -include, and the compiled file next to it.
    std::filesystem::path PchHeader() const;
    std::filesystem::path PchFile() const;
    std::vector<std::string> PchCommand() const;

    // Compile `source` to the executable `output`, using the precompiled
    // header when `usePch`.
    std::vector<std::string> CompileCommand(const std::filesystem::path& source,
                                            const std::filesystem::path& output,
                                            bool usePch) const;
};

// The folder with the runtime headers: $MPP_RUNTIME_INCLUDE_DIR, else
// runtime/include next to the executable, else the build folder this was
// compiled in. Empty if none has mpp/mpp.hpp.
std::filesystem::path FindRuntimeIncludeDir();

// $CXX, else the first of c++, clang++, g++ on PATH; checks it runs.
std::optional<Toolchain> FindToolchain(std::string& error,
                                      ToolchainProblem* problem = nullptr);

// Validate and remember a compiler selected in the setup dialog.
bool SaveCompiler(const std::filesystem::path& compiler, std::string& error);

}  // namespace run
