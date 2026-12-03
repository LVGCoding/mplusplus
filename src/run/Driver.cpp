#include "Driver.h"

#include "Process.h"
#include "Toolchain.h"

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <utility>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace run {
namespace {
using Clock = std::chrono::steady_clock;

// Most compiler errors are useless past the first screen.
constexpr std::size_t maxCompilerLines = 40;

std::string Seconds(Clock::duration duration) {
    char text[32];
    std::snprintf(text, sizeof text, "%.2f s",
                  std::chrono::duration<double>(duration).count());
    return text;
}

int ProcessId() {
#ifdef _WIN32
    return _getpid();
#else
    return static_cast<int>(getpid());
#endif
}

#ifdef _WIN32
// What a Windows crash code (an NTSTATUS) means, for the crash message.
std::string CrashName(int code) {
    switch (static_cast<unsigned long>(code)) {
    case 0xC0000005ul:
        return "access violation";
    case 0xC00000FDul:
        return "stack overflow";
    case 0xC0000094ul:
        return "integer division by zero";
    case 0xC000008Eul:
        return "floating-point division by zero";
    case 0xC000001Dul:
        return "illegal instruction";
    case 0xC0000409ul:
        return "aborted";
    case 0xC0000135ul:
        return "a DLL it needs was not found";
    case 0xC0000139ul:
        return "a DLL it needs is the wrong version";
    }
    char text[16];
    std::snprintf(text, sizeof text, "0x%08lX", static_cast<unsigned long>(code));
    return text;
}
#endif

// A folder for this editor's runs, so two open editors don't collide.
fs::path RunDir(const Toolchain& toolchain) {
    return toolchain.cacheDir / "runs" / std::to_string(ProcessId());
}

bool WriteFile(const fs::path& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
    return static_cast<bool>(file);
}

// Runs `command` to the end, or until `stop` / the deadline. Each line goes
// to `onLine`. Returns how it ended; if it didn't start, `error` says why.
enum class Ending { Finished, Stopped, TimedOut, NotStarted };
template <class OnLine>
Ending RunCommand(const std::vector<std::string>& command,
                  const std::vector<std::pair<std::string, std::string>>& environment,
                  std::optional<Clock::time_point> deadline, const std::atomic<bool>& stop,
                  OnLine&& onLine, Process::ExitStatus& status, std::string& error) {
    Process process;
    if (!process.Start(command, environment, error)) {
        return Ending::NotStarted;
    }
    std::vector<Process::Line> lines;
    Ending ending = Ending::Finished;
    while (process.ReadLines(50, lines)) {
        for (auto& line : lines) {
            onLine(line);
        }
        lines.clear();
        if (stop) {
            ending = Ending::Stopped;
        } else if (deadline && Clock::now() > *deadline) {
            ending = Ending::TimedOut;
        }
        if (ending != Ending::Finished) {
            process.Kill();
            break;
        }
    }
    for (auto& line : lines) {
        onLine(line);
    }
    status = process.Wait();
    return ending;
}

// Held while the precompiled header is built, so a Job and the Warmup never
// build it at the same time.
std::mutex pchMutex;

enum class Pch { Ready, Failed, Stopped };

// The runtime header (Eigen, Boost) takes seconds to compile; compile it once
// and reuse it. If another build is in progress, wait for it. Messages go to
// `emit`; on Failed, runs compile without it.
Pch PreparePch(const Toolchain& toolchain, const std::atomic<bool>& stop,
               const std::function<void(OutputLine::Kind, std::string)>& emit) {
    using Kind = OutputLine::Kind;
    std::error_code fsError;
    if (fs::exists(toolchain.PchFile(), fsError)) {
        return Pch::Ready;
    }
    emit(Kind::Info, "Preparing the math libraries (only needed once)...");
    std::unique_lock lock(pchMutex, std::defer_lock);
    while (!lock.try_lock()) {
        if (stop) {
            return Pch::Stopped;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    // The build we waited for may have made it.
    if (fs::exists(toolchain.PchFile(), fsError)) {
        return Pch::Ready;
    }
    fs::create_directories(toolchain.PchHeader().parent_path(), fsError);
    WriteFile(toolchain.PchHeader(), "#include <mpp/mpp.hpp>\n");
    const fs::path partial = toolchain.PchFile().string() + ".partial";
    auto command = toolchain.PchCommand();
    command.back() = partial.string();
    std::vector<std::string> errors;
    Process::ExitStatus status;
    std::string error;
    const Ending ending = RunCommand(
        command, toolchain.CompilerEnvironment(), std::nullopt, stop,
        [&](const Process::Line& line) { errors.push_back(line.text); }, status, error);
    if (ending == Ending::NotStarted) {
        emit(Kind::Error, error);
    }
    if (ending == Ending::Stopped) {
        fs::remove(partial, fsError);
        return Pch::Stopped;
    }
    if (ending == Ending::Finished && status.Succeeded()) {
        // Renamed into place only when complete, so a stopped build never
        // leaves a broken header behind.
        fs::rename(partial, toolchain.PchFile(), fsError);
        return fsError ? Pch::Failed : Pch::Ready;
    }
    fs::remove(partial, fsError);
    emit(Kind::Info, "Couldn't precompile the math libraries; runs will be slower.");
    for (std::size_t i = 0; i < errors.size() && i < maxCompilerLines; ++i) {
        emit(Kind::Info, errors[i]);
    }
    return Pch::Failed;
}

// Where a program is compiled: named after a hash of its C++ and the
// compiler, so a program compiled ahead (Prebuild) is found by its Run.
struct Build {
    std::string name;
    fs::path source;
    fs::path executable;
};

Build BuildFor(const Toolchain& toolchain, const std::string& cppSource) {
    // FNV-1a: stays the same between runs.
    std::uint64_t hash = 14695981039346656037ull;
    const std::string runtime = toolchain.PchHeader().string();
    for (const std::string* text : {&cppSource, &toolchain.compiler, &toolchain.version, &runtime}) {
        for (const unsigned char c : *text) {
            hash = (hash ^ c) * 1099511628211ull;
        }
        hash = (hash ^ 0xFF) * 1099511628211ull;
    }
    char name[17];
    std::snprintf(name, sizeof name, "%016llx", static_cast<unsigned long long>(hash));
    const fs::path dir = RunDir(toolchain) / "builds";
    Build build;
    build.name = name;
    build.source = dir / (build.name + ".cpp");
#ifdef _WIN32
    build.executable = dir / (build.name + ".exe");
#else
    build.executable = dir / build.name;
#endif
    return build;
}

// Delete all but the newest few programs, so editing doesn't fill the disk.
// A program that is still running can't be deleted on Windows; it is left.
void RemoveOldBuilds(const fs::path& dir) {
    constexpr std::size_t keep = 4;
    std::error_code error;
    std::vector<std::pair<fs::file_time_type, std::string>> names;
    for (const auto& entry : fs::directory_iterator(dir, error)) {
        const std::string file = entry.path().filename().string();
        const std::string name = file.substr(0, file.find('.'));
        const auto time = entry.last_write_time(error);
        auto it = std::find_if(names.begin(), names.end(),
                               [&](const auto& seen) { return seen.second == name; });
        if (it == names.end()) {
            names.emplace_back(time, name);
        } else if (time > it->first) {
            it->first = time;
        }
    }
    if (names.size() <= keep) {
        return;
    }
    std::sort(names.begin(), names.end(), std::greater<>());
    for (const auto& entry : fs::directory_iterator(dir, error)) {
        const std::string file = entry.path().filename().string();
        const std::string name = file.substr(0, file.find('.'));
        const bool kept = std::any_of(names.begin(), names.begin() + keep,
                                      [&](const auto& newest) { return newest.second == name; });
        if (!kept) {
            fs::remove(entry.path(), error);
        }
    }
}

// Held while a program is compiled, so a Run waits for the Prebuild of the
// same program instead of compiling it a second time.
std::mutex compileMutex;

enum class Built { Ready, Failed, Stopped, NotStarted };

// Compile `cppSource` to `build.executable`, unless it is already there.
// The compiler's output goes to `compilerOutput`; for NotStarted, `error`
// says why.
Built BuildProgram(const Toolchain& toolchain, const Build& build, const std::string& cppSource,
                   bool usePch, const std::atomic<bool>& stop,
                   std::vector<std::string>& compilerOutput, std::string& error) {
    std::error_code fsError;
    std::unique_lock lock(compileMutex, std::defer_lock);
    while (!lock.try_lock()) {
        if (stop) {
            return Built::Stopped;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    // The build we waited for may have been this program.
    if (fs::exists(build.executable, fsError)) {
        return Built::Ready;
    }
    const fs::path dir = build.executable.parent_path();
    fs::create_directories(dir, fsError);
    if (!WriteFile(build.source, cppSource)) {
        error = "Couldn't write " + build.source.string();
        return Built::NotStarted;
    }
    // Moved into place only when complete, so a stopped compile never
    // leaves a broken program behind.
    fs::path partial = dir / (build.name + ".partial");
#ifdef _WIN32
    partial += ".exe";
#endif
    Process::ExitStatus status;
    Ending ending = RunCommand(
        toolchain.CompileCommand(build.source, partial, usePch), toolchain.CompilerEnvironment(),
        std::nullopt, stop,
        [&](const Process::Line& line) { compilerOutput.push_back(line.text); }, status, error);
    const bool rejectedPch = usePch && ending == Ending::Finished && !status.Succeeded() &&
        std::any_of(compilerOutput.begin(), compilerOutput.end(), [](const std::string& line) {
            return line.find("precompiled header") != std::string::npos ||
                   line.find("PCH") != std::string::npos ||
                   line.find("AST file") != std::string::npos;
        });
    if (rejectedPch && !stop) {
        // A dependency may have changed since toolchain discovery, or a
        // compiler/system update may reject an old cache. Discard it and
        // retry this program normally; a later compile rebuilds the PCH.
        {
            std::lock_guard pchLock(pchMutex);
            fs::remove(toolchain.PchFile(), fsError);
        }
        compilerOutput.clear();
        ending = RunCommand(
            toolchain.CompileCommand(build.source, partial, false), toolchain.CompilerEnvironment(),
            std::nullopt, stop,
            [&](const Process::Line& line) { compilerOutput.push_back(line.text); }, status, error);
    }
    if (ending == Ending::NotStarted) {
        return Built::NotStarted;
    }
    if (ending != Ending::Finished || !status.Succeeded()) {
        fs::remove(partial, fsError);
        return ending == Ending::Stopped ? Built::Stopped : Built::Failed;
    }
    fs::rename(partial, build.executable, fsError);
    if (fsError) {
        error = "Couldn't create " + build.executable.string() + ": " + fsError.message();
        return Built::NotStarted;
    }
    RemoveOldBuilds(dir);
    return Built::Ready;
}
}  // namespace

Job::~Job() {
    Stop();
    if (thread_.joinable()) {
        thread_.join();
    }
}

void Job::Start(std::string cppSource, Options options) {
    Stop();
    if (thread_.joinable()) {
        thread_.join();
    }
    stopRequested_ = false;
    needsCompiler_ = false;
    running_ = true;
    thread_ = std::thread(&Job::Work, this, std::move(cppSource), options);
}

void Job::Stop() {
    if (running_) {
        stopRequested_ = true;
    }
}

void Job::Wait() {
    if (thread_.joinable()) {
        thread_.join();
    }
}

std::vector<std::string> Job::TakeResults() {
    std::lock_guard lock(mutex_);
    return std::exchange(results_, {});
}

std::vector<OutputLine> Job::TakeOutput() {
    std::lock_guard lock(mutex_);
    return std::exchange(output_, {});
}

void Job::Emit(OutputLine::Kind kind, std::string text) {
    std::lock_guard lock(mutex_);
    output_.push_back({kind, std::move(text)});
}

void Job::Work(std::string cppSource, Options options) {
    using Kind = OutputLine::Kind;
    // RunCommand until Stop(), reporting a command that couldn't start.
    auto runCommand = [&](const std::vector<std::string>& command,
                          const std::vector<std::pair<std::string, std::string>>& environment,
                          std::optional<Clock::time_point> deadline, auto&& onLine,
                          Process::ExitStatus& status) {
        std::string error;
        const Ending ending =
            RunCommand(command, environment, deadline, stopRequested_, onLine, status, error);
        if (ending == Ending::NotStarted) {
            Emit(Kind::Error, error);
        }
        return ending;
    };

    auto finish = [&] { running_ = false; };

    std::string error;
    ToolchainProblem problem;
    const auto toolchain = FindToolchain(error, &problem);
    if (!toolchain) {
        needsCompiler_ = problem == ToolchainProblem::MissingCompiler;
        Emit(Kind::Error, error);
        return finish();
    }

    std::error_code fsError;
    const fs::path runDir = RunDir(*toolchain);
    fs::create_directories(runDir, fsError);
    const Build build = BuildFor(*toolchain, cppSource);
    const fs::path& executable = build.executable;
    const fs::path results = runDir / "results.jsonl";

    if (fs::exists(executable, fsError)) {
        // Compiled in the background while the document was edited (Prebuild).
        Emit(Kind::Info, "Compiled in advance.");
    } else {
        const Pch pch = PreparePch(
            *toolchain, stopRequested_,
            [this](Kind kind, std::string text) { Emit(kind, std::move(text)); });
        if (pch == Pch::Stopped) {
            Emit(Kind::Info, "Stopped.");
            return finish();
        }
        Emit(Kind::Info, "Compiling...");
        const auto compileStart = Clock::now();
        std::vector<std::string> compilerOutput;
        const Built built = BuildProgram(*toolchain, build, cppSource, pch == Pch::Ready,
                                         stopRequested_, compilerOutput, error);
        if (built == Built::NotStarted) {
            Emit(Kind::Error, error);
            return finish();
        }
        if (built == Built::Stopped) {
            Emit(Kind::Info, "Stopped.");
            return finish();
        }
        if (built == Built::Failed) {
            // The checker should catch every mistake in the document first, so
            // this is a bug in M++'s code generation, not the user's fault.
            Emit(Kind::Error,
                 "Internal error: the generated C++ didn't compile. This is a bug in M++.");
            for (std::size_t i = 0; i < compilerOutput.size() && i < maxCompilerLines; ++i) {
                Emit(Kind::Error, compilerOutput[i]);
            }
            if (compilerOutput.size() > maxCompilerLines) {
                Emit(Kind::Error, "...");
            }
            Emit(Kind::Error, "The generated program is " + build.source.string());
            return finish();
        }
        Emit(Kind::Info, "Compiled in " + Seconds(Clock::now() - compileStart) + ".");
    }

    fs::remove(results, fsError);
    const auto runStart = Clock::now();
    const auto deadline =
        runStart + std::chrono::duration_cast<Clock::duration>(
                       std::chrono::duration<double>(options.timeLimitSeconds));
    Process::ExitStatus status;
    const Ending ran = runCommand(
        {executable.string()}, {{"MPP_RESULTS", results.string()}}, deadline,
        [&](const Process::Line& line) {
            Emit(line.fromStderr ? Kind::Error : Kind::Output, line.text);
        },
        status);
    const std::string elapsed = Seconds(Clock::now() - runStart);
    {
        // What the program sent to the editor, even if it stopped early.
        std::ifstream in(results);
        std::vector<std::string> lines;
        for (std::string line; std::getline(in, line);) {
            lines.push_back(std::move(line));
        }
        std::lock_guard lock(mutex_);
        results_ = std::move(lines);
    }
    switch (ran) {
    case Ending::NotStarted:
        break;
    case Ending::Stopped:
        Emit(Kind::Info, "Stopped after " + elapsed + ".");
        break;
    case Ending::TimedOut:
        Emit(Kind::Error, "Stopped: the program ran longer than the time limit (" + elapsed + ").");
        break;
    case Ending::Finished:
        if (status.Succeeded()) {
            Emit(Kind::Info, "Finished in " + elapsed + ".");
        } else if (status.exited) {
            Emit(Kind::Error, "The program stopped with an error.");
        } else {
#ifdef _WIN32
            Emit(Kind::Error, "The program crashed (" + CrashName(status.signal) + ").");
#else
            const char* name = strsignal(status.signal);
            Emit(Kind::Error, std::string("The program crashed (") +
                                  (name ? name : std::to_string(status.signal)) + ").");
#endif
        }
        break;
    }
    finish();
}

Warmup::~Warmup() {
    stopRequested_ = true;
    if (thread_.joinable()) {
        thread_.join();
    }
}

void Warmup::Start() {
    if (thread_.joinable()) {
        return;
    }
    thread_ = std::thread([this] {
        std::string error;
        if (const auto toolchain = FindToolchain(error)) {
            PreparePch(*toolchain, stopRequested_, [](OutputLine::Kind, std::string) {});
        }
    });
}

Prebuild::~Prebuild() {
    stopRequested_ = true;
    Wait();
}

void Prebuild::Start(std::string cppSource) {
    if (cppSource == source_ && !stopRequested_) {
        return;
    }
    stopRequested_ = true;
    Wait();
    stopRequested_ = false;
    source_ = cppSource;
    thread_ = std::thread([this, cppSource = std::move(cppSource)] {
        std::string error;
        const auto toolchain = FindToolchain(error);
        if (!toolchain) {
            return;
        }
        const Build build = BuildFor(*toolchain, cppSource);
        std::error_code fsError;
        if (fs::exists(build.executable, fsError)) {
            return;
        }
        const Pch pch =
            PreparePch(*toolchain, stopRequested_, [](OutputLine::Kind, std::string) {});
        if (pch == Pch::Stopped) {
            return;
        }
        std::vector<std::string> compilerOutput;
        BuildProgram(*toolchain, build, cppSource, pch == Pch::Ready, stopRequested_,
                     compilerOutput, error);
    });
}

void Prebuild::StopUnless(const std::string& cppSource) {
    if (cppSource != source_) {
        stopRequested_ = true;
        source_.clear();
    }
}

void Prebuild::Wait() {
    if (thread_.joinable()) {
        thread_.join();
    }
}

}  // namespace run
