// Compiling and running programs with run::Job. These start the real
// compiler, so they are slow the first time (the runtime's precompiled header
// is built once and cached), and skipped when no compiler is installed.

#include "run/Driver.h"
#include "run/Process.h"
#include "run/Toolchain.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {
using Kind = run::OutputLine::Kind;

class ScopedEnvironment {
public:
    ScopedEnvironment(std::string name, const std::string& value) : name_(std::move(name)) {
        if (const char* previous = std::getenv(name_.c_str())) previous_ = previous;
        Set(value.c_str());
    }
    ~ScopedEnvironment() { Set(previous_ ? previous_->c_str() : nullptr); }
private:
    std::string name_;
    std::optional<std::string> previous_;
    void Set(const char* value) {
#ifdef _WIN32
        _putenv_s(name_.c_str(), value ? value : "");
#else
        if (value) setenv(name_.c_str(), value, 1);
        else unsetenv(name_.c_str());
#endif
    }
};

std::filesystem::path ResolveCompiler(const std::string& compiler) {
    const std::filesystem::path direct(std::u8string(compiler.begin(), compiler.end()));
    if (direct.is_absolute()) return direct;
    const char* path = std::getenv("PATH");
    std::istringstream paths(path ? path : "");
    std::string directory;
#ifdef _WIN32
    constexpr char separator = ';';
#else
    constexpr char separator = ':';
#endif
    while (std::getline(paths, directory, separator)) {
        auto candidate = std::filesystem::path(directory) / direct;
#ifdef _WIN32
        if (!candidate.has_extension()) candidate += ".exe";
#endif
        if (std::filesystem::is_regular_file(candidate)) return std::filesystem::absolute(candidate);
    }
    return {};
}

// Points the cache at an empty folder while it exists, so the precompiled
// header is really built.
class FreshCache {
public:
    FreshCache() {
        dir_ = std::filesystem::temp_directory_path() /
               ("mplusplus-test-cache-" + std::to_string(
                   std::chrono::steady_clock::now().time_since_epoch().count()));
        std::filesystem::create_directories(dir_);
        if (const char* old = std::getenv(name)) {
            old_ = old;
        }
        Set(dir_.string().c_str());
    }
    ~FreshCache() {
        Set(old_ ? old_->c_str() : "");
        std::error_code error;
        std::filesystem::remove_all(dir_, error);
    }

    const std::filesystem::path& Dir() const { return dir_; }

private:
#ifdef _WIN32
    static constexpr const char* name = "LOCALAPPDATA";
    static void Set(const char* value) { _putenv_s(name, value); }
#else
    static constexpr const char* name = "XDG_CACHE_HOME";
    static void Set(const char* value) { setenv(name, value, 1); }
#endif
    std::filesystem::path dir_;
    std::optional<std::string> old_;
};

class RunJobTest : public ::testing::Test {
protected:
    void SetUp() override {
        std::string error;
        if (!run::FindToolchain(error)) {
            GTEST_SKIP() << error;
        }
    }

    // Run `body` as the program's top level and return its output.
    static std::vector<run::OutputLine> RunMain(const std::string& body,
                                                run::Job::Options options = {}) {
        run::Job job;
        job.Start("#include <mpp/mpp.hpp>\nint main() { return mpp::run([] {\n" + body +
                      "\n}); }\n",
                  options);
        job.Wait();
        EXPECT_FALSE(job.Running());
        return job.TakeOutput();
    }

    static std::vector<std::string> Lines(const std::vector<run::OutputLine>& output, Kind kind) {
        std::vector<std::string> lines;
        for (const auto& line : output) {
            if (line.kind == kind) {
                lines.push_back(line.text);
            }
        }
        return lines;
    }

    static bool Contains(const std::vector<run::OutputLine>& output, Kind kind,
                         const std::string& text) {
        for (const auto& line : output) {
            if (line.kind == kind && line.text.find(text) != std::string::npos) {
                return true;
            }
        }
        return false;
    }
};

// A tiny private runtime reproduces PCH invalidation without modifying the
// real headers or spending seconds precompiling Eigen and Boost in each test.
class RuntimeCacheTest : public RunJobTest {
protected:
    FreshCache cache_;
    std::filesystem::path include_;
    std::optional<std::string> oldInclude_;
    bool changedEnvironment_ = false;
    const std::string program_ =
        "#include <mpp/mpp.hpp>\n#include <cstdio>\n"
        "int main() { std::printf(\"%d\\n\", mathValue()); }\n";

    static void SetInclude(const char* value) {
#ifdef _WIN32
        _putenv_s("MPP_RUNTIME_INCLUDE_DIR", value);
#else
        setenv("MPP_RUNTIME_INCLUDE_DIR", value, 1);
#endif
    }

    void SetUp() override {
        RunJobTest::SetUp();
        if (IsSkipped()) {
            return;
        }
        include_ = cache_.Dir() / "include";
        std::filesystem::create_directories(include_ / "mpp" / "detail");
        Write(include_ / "mpp" / "mpp.hpp", "#pragma once\n#include \"detail/value.hpp\"\n");
        Write(include_ / "mpp" / "detail" / "value.hpp",
              "#pragma once\ninline int mathValue() { return 7; }\n");
        if (const char* old = std::getenv("MPP_RUNTIME_INCLUDE_DIR")) {
            oldInclude_ = old;
        }
        SetInclude(include_.string().c_str());
        changedEnvironment_ = true;
    }

    void TearDown() override {
        if (changedEnvironment_) {
            SetInclude(oldInclude_ ? oldInclude_->c_str() : "");
        }
    }

    static void Write(const std::filesystem::path& path, const std::string& text) {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(file);
        file << text;
        ASSERT_TRUE(file);
    }

    std::vector<run::OutputLine> RunProgram(const std::string& suffix = {}) {
        run::Job job;
        job.Start(program_ + suffix);
        job.Wait();
        return job.TakeOutput();
    }
};
}  // namespace

TEST_F(RuntimeCacheTest, TimestampOnlyChangesInvalidateThePchAndProgramCaches) {
    std::string error;
    const auto before = run::FindToolchain(error);
    ASSERT_TRUE(before) << error;
    EXPECT_EQ(Lines(RunProgram(), Kind::Output), std::vector<std::string>{"7"});
    ASSERT_TRUE(std::filesystem::exists(before->PchFile()));
    const auto header = include_ / "mpp" / "mpp.hpp";
    std::filesystem::last_write_time(
        header, std::filesystem::last_write_time(header) + std::chrono::seconds(2));
    const auto after = run::FindToolchain(error);
    ASSERT_TRUE(after) << error;
    EXPECT_NE(before->PchFile(), after->PchFile());
    const auto output = RunProgram();
    EXPECT_EQ(Lines(output, Kind::Output), std::vector<std::string>{"7"});
    EXPECT_FALSE(Contains(output, Kind::Info, "Compiled in advance"));
    EXPECT_FALSE(Contains(output, Kind::Error, "Internal error"));
    EXPECT_TRUE(std::filesystem::exists(after->PchFile()));
}

TEST_F(RuntimeCacheTest, ChangedNestedHeadersRebuildAnUnchangedProgram) {
    EXPECT_EQ(Lines(RunProgram(), Kind::Output), std::vector<std::string>{"7"});
    const auto header = include_ / "mpp" / "detail" / "value.hpp";
    const auto time = std::filesystem::last_write_time(header);
    Write(header, "#pragma once\ninline int mathValue() { return 9; }\n");
    // Content changes still invalidate the cache if size and timestamp match.
    std::filesystem::last_write_time(header, time);
    const auto output = RunProgram();
    EXPECT_EQ(Lines(output, Kind::Output), std::vector<std::string>{"9"});
    EXPECT_FALSE(Contains(output, Kind::Error, "Internal error"));
}

TEST_F(RuntimeCacheTest, ThirdPartyHeaderTimestampsInvalidateThePch) {
    std::filesystem::create_directories(include_ / "Eigen");
    const auto header = include_ / "Eigen" / "Core";
    Write(header, "// third-party header\n");
    std::string error;
    const auto before = run::FindToolchain(error);
    ASSERT_TRUE(before) << error;
    std::filesystem::last_write_time(
        header, std::filesystem::last_write_time(header) + std::chrono::seconds(2));
    const auto after = run::FindToolchain(error);
    ASSERT_TRUE(after) << error;
    EXPECT_NE(before->PchFile(), after->PchFile());
}

TEST_F(RuntimeCacheTest, RejectedPchIsDiscardedAndTheProgramRunsWithoutIt) {
    std::string error;
    const auto toolchain = run::FindToolchain(error);
    ASSERT_TRUE(toolchain) << error;
    if (!toolchain->isClang) {
        GTEST_SKIP() << "Clang explicitly rejects invalid PCH files; GCC falls back itself.";
    }
    EXPECT_EQ(Lines(RunProgram(), Kind::Output), std::vector<std::string>{"7"});
    ASSERT_TRUE(std::filesystem::exists(toolchain->PchFile()));
    Write(toolchain->PchFile(), "invalid precompiled header\n");
    const auto output = RunProgram("// force a fresh program compile\n");
    EXPECT_EQ(Lines(output, Kind::Output), std::vector<std::string>{"7"});
    EXPECT_FALSE(Contains(output, Kind::Error, "Internal error"));
    EXPECT_FALSE(std::filesystem::exists(toolchain->PchFile()));
    EXPECT_EQ(Lines(RunProgram("// rebuild the PCH\n"), Kind::Output),
              std::vector<std::string>{"7"});
    EXPECT_TRUE(std::filesystem::exists(toolchain->PchFile()));
}

TEST_F(RuntimeCacheTest, SelectedCompilerIsValidatedRememberedAndUsed) {
    const ScopedEnvironment config("XDG_CONFIG_HOME", (cache_.Dir() / "config").string());
    std::string error;
    const auto detected = run::FindToolchain(error);
    ASSERT_TRUE(detected) << error;
    const auto compiler = ResolveCompiler(detected->compiler);
    ASSERT_FALSE(compiler.empty());
    const ScopedEnvironment clearOverride("CXX", "");
    ASSERT_TRUE(run::SaveCompiler(compiler, error)) << error;
    const auto selected = run::FindToolchain(error);
    ASSERT_TRUE(selected) << error;
    EXPECT_EQ(std::filesystem::path(std::u8string(selected->compiler.begin(), selected->compiler.end())),
              compiler);
    EXPECT_FALSE(run::SaveCompiler(cache_.Dir() / "missing-compiler", error));
    EXPECT_FALSE(error.empty());
    const auto stillSelected = run::FindToolchain(error);
    ASSERT_TRUE(stillSelected) << error;
    EXPECT_EQ(stillSelected->compiler, selected->compiler);
    const auto explicitPath = (compiler.parent_path() / "." / compiler.filename()).u8string();
    const std::string explicitCompiler(explicitPath.begin(), explicitPath.end());
    const ScopedEnvironment override("CXX", explicitCompiler);
    const auto overridden = run::FindToolchain(error);
    ASSERT_TRUE(overridden) << error;
    EXPECT_EQ(overridden->compiler, explicitCompiler);
}

#ifndef _WIN32
TEST_F(RuntimeCacheTest, MissingCompilerRequestsSetupOnlyOnce) {
    const ScopedEnvironment config("XDG_CONFIG_HOME", (cache_.Dir() / "config").string());
    const ScopedEnvironment compiler("CXX", "/no/such/compiler");
    const ScopedEnvironment search("PATH", (cache_.Dir() / "empty-path").string());
    run::Job job;
    job.Start(program_);
    job.Wait();
    EXPECT_TRUE(job.TakeCompilerSetupRequest());
    EXPECT_FALSE(job.TakeCompilerSetupRequest());
    EXPECT_FALSE(Contains(job.TakeOutput(), Kind::Error, "Internal error"));
    std::string error;
    run::ToolchainProblem problem;
    EXPECT_FALSE(run::FindToolchain(error, &problem));
    EXPECT_EQ(problem, run::ToolchainProblem::MissingCompiler);
}

TEST_F(RuntimeCacheTest, CompilerSelectionChecksMoreThanItsVersion) {
    const ScopedEnvironment config("XDG_CONFIG_HOME", (cache_.Dir() / "config").string());
    const auto compiler = cache_.Dir() / "incomplete-clang++";
    Write(compiler, "#!/bin/sh\nif [ \"$1\" = --version ]; then\n"
                    "printf 'clang version test\\n'\nexit 0\nfi\nexit 1\n");
    std::filesystem::permissions(compiler, std::filesystem::perms::owner_exec,
                                 std::filesystem::perm_options::add);
    std::string error;
    EXPECT_FALSE(run::SaveCompiler(compiler, error));
    EXPECT_NE(error.find("C++20"), std::string::npos);
    EXPECT_FALSE(std::filesystem::exists(cache_.Dir() / "config/mplusplus/compiler.txt"));
}
#endif

TEST_F(RunJobTest, PrintsTheProgramsOutput) {
    const auto output = RunMain(R"(mpp::print("x = ", 0.1 + 0.2); mpp::print(true, " ", std::int64_t{42});)");
    EXPECT_EQ(Lines(output, Kind::Output),
              (std::vector<std::string>{"x = 0.3", "true 42"}));
    EXPECT_TRUE(Contains(output, Kind::Info, "Finished"));
}

TEST_F(RunJobTest, RuntimeLibrariesAreAvailable) {
    const auto output = RunMain(R"(
        Eigen::Matrix2d a{{2, 0}, {0, 4}};
        mpp::print(a.determinant());
        boost::math::normal_distribution<double> n(0, 1);
        mpp::print(boost::math::cdf(n, 0.0));)");
    EXPECT_EQ(Lines(output, Kind::Output), (std::vector<std::string>{"8", "0.5"}));
}

TEST_F(RunJobTest, RuntimeErrorsNameTheirLocation) {
    const auto output = RunMain(R"(mpp::where = 7; mpp::fail("index 4 out of range");)");
    EXPECT_TRUE(Contains(output, Kind::Error, "error:7: index 4 out of range"));
    EXPECT_TRUE(Contains(output, Kind::Error, "stopped with an error"));
}

TEST_F(RunJobTest, CodeThatDoesNotCompileIsReportedAsAnInternalError) {
    const auto output = RunMain("this is not C++;");
    EXPECT_TRUE(Contains(output, Kind::Error, "Internal error"));
    EXPECT_FALSE(Contains(output, Kind::Info, "Finished"));
}

TEST_F(RunJobTest, TimeLimitStopsEndlessPrograms) {
    const auto output = RunMain("for (;;) {}", {.timeLimitSeconds = 0.3});
    EXPECT_TRUE(Contains(output, Kind::Error, "time limit"));
}

TEST_F(RunJobTest, StopKillsARunningProgram) {
    run::Job job;
    job.Start(R"(#include <mpp/mpp.hpp>
                 int main() { return mpp::run([] { mpp::print("started"); for (;;) {} }); })");
    // Wait until it is running, then stop it.
    bool started = false;
    std::vector<run::OutputLine> output;
    for (int i = 0; i < 600 && !started; ++i) {
        for (auto& line : job.TakeOutput()) {
            started |= line.text == "started";
            output.push_back(line);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    ASSERT_TRUE(started);
    job.Stop();
    job.Wait();
    EXPECT_FALSE(job.Running());
    for (auto& line : job.TakeOutput()) {
        output.push_back(line);
    }
    EXPECT_TRUE(Contains(output, Kind::Info, "Stopped"));
}

TEST_F(RunJobTest, ARunStartedDuringTheWarmupWaitsForIt) {
    FreshCache cache;
    std::string error;
    const auto toolchain = run::FindToolchain(error);
    ASSERT_TRUE(toolchain) << error;
    {
        run::Warmup warmup;
        warmup.Start();
        const auto output = RunMain("mpp::print(\"hi\");");
        EXPECT_FALSE(Contains(output, Kind::Info, "Couldn't precompile"));
        EXPECT_EQ(Lines(output, Kind::Output), std::vector<std::string>{"hi"});
    }
    EXPECT_TRUE(std::filesystem::exists(toolchain->PchFile()));
}

TEST_F(RunJobTest, StoppingTheWarmupLeavesNoPartialHeader) {
    FreshCache cache;
    std::string error;
    const auto toolchain = run::FindToolchain(error);
    ASSERT_TRUE(toolchain) << error;
    {
        run::Warmup warmup;
        warmup.Start();
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    EXPECT_FALSE(std::filesystem::exists(toolchain->PchFile().string() + ".partial"));
}

TEST_F(RunJobTest, ARunUsesTheProgramCompiledInAdvance) {
    const std::string program =
        "#include <mpp/mpp.hpp>\nint main() { return mpp::run([] { mpp::print(\"ahead\"); }); }\n";
    run::Prebuild prebuild;
    prebuild.Start(program);
    prebuild.Wait();
    run::Job job;
    job.Start(program);
    job.Wait();
    const auto output = job.TakeOutput();
    EXPECT_TRUE(Contains(output, Kind::Info, "Compiled in advance"));
    EXPECT_EQ(Lines(output, Kind::Output), std::vector<std::string>{"ahead"});
}

TEST_F(RunJobTest, ARunStartedDuringThePrebuildWaitsForIt) {
    const std::string program =
        "#include <mpp/mpp.hpp>\nint main() { return mpp::run([] { mpp::print(\"waited\"); }); }\n";
    run::Prebuild prebuild;
    prebuild.Start(program);
    const auto output = [&] {
        run::Job job;
        job.Start(program);
        job.Wait();
        return job.TakeOutput();
    }();
    EXPECT_FALSE(Contains(output, Kind::Error, "Internal error"));
    EXPECT_EQ(Lines(output, Kind::Output), std::vector<std::string>{"waited"});
}

TEST_F(RunJobTest, ChangingTheProgramStopsTheOldPrebuild) {
    run::Prebuild prebuild;
    prebuild.Start(
        "#include <mpp/mpp.hpp>\nint main() { return mpp::run([] { mpp::print(\"old\"); }); }\n");
    // What the UI does when Run is pressed on different code.
    prebuild.StopUnless("a different program");
    const auto output = RunMain("mpp::print(\"new\");", {});
    EXPECT_EQ(Lines(output, Kind::Output), std::vector<std::string>{"new"});
}

TEST(Process, CollectsStdoutAndStderrSeparately) {
    std::vector<run::Process::Line> lines;
    run::Process::ExitStatus status;
    std::string error;
    ASSERT_TRUE(run::RunAndCollect({"sh", "-c", "echo out; echo err >&2; printf last"}, lines,
                                   status, error))
        << error;
    EXPECT_TRUE(status.Succeeded());
    ASSERT_EQ(lines.size(), 3u);
    int stderrLines = 0;
    for (const auto& line : lines) {
        stderrLines += line.fromStderr;
    }
    EXPECT_EQ(stderrLines, 1);
}

TEST(Process, ReportsAProgramThatCannotStart) {
    std::vector<run::Process::Line> lines;
    run::Process::ExitStatus status;
    std::string error;
    EXPECT_FALSE(run::RunAndCollect({"/no/such/program"}, lines, status, error));
    EXPECT_FALSE(error.empty());
}
