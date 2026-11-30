#include "Process.h"

namespace run {
namespace {
// Move the complete lines at the front of `pending` into `lines`.
void TakeLines(std::string& pending, bool fromStderr, std::vector<Process::Line>& lines) {
    std::size_t start = 0;
    for (std::size_t end; (end = pending.find('\n', start)) != std::string::npos; start = end + 1) {
        std::size_t length = end - start;
        if (length > 0 && pending[start + length - 1] == '\r') {
            --length;
        }
        lines.push_back({pending.substr(start, length), fromStderr});
    }
    pending.erase(0, start);
}
}  // namespace

// Out of line so Process::Windows is complete where it is destroyed.
Process::Process() = default;
}  // namespace run

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <chrono>
#include <condition_variable>
#include <cwchar>
#include <mutex>
#include <string_view>
#include <thread>

namespace run {
namespace {
std::wstring Widen(const std::string& text) {
    if (text.empty()) {
        return {};
    }
    const int length = static_cast<int>(text.size());
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), length, nullptr, 0);
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), length, wide.data(), size);
    return wide;
}

std::string ErrorText(DWORD code) {
    char* buffer = nullptr;
    FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                       FORMAT_MESSAGE_IGNORE_INSERTS,
                   nullptr, code, 0, reinterpret_cast<LPSTR>(&buffer), 0, nullptr);
    std::string text = buffer ? buffer : "error " + std::to_string(code);
    LocalFree(buffer);
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' ')) {
        text.pop_back();
    }
    return text;
}

// Quote one argument the way CommandLineToArgvW and the C runtime split them.
void AppendArgument(std::wstring& line, const std::wstring& argument) {
    if (!line.empty()) {
        line += L' ';
    }
    if (!argument.empty() && argument.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        line += argument;
        return;
    }
    line += L'"';
    for (auto it = argument.begin();; ++it) {
        std::size_t backslashes = 0;
        while (it != argument.end() && *it == L'\\') {
            ++it;
            ++backslashes;
        }
        if (it == argument.end()) {
            // Doubled so they don't escape the closing quote.
            line.append(backslashes * 2, L'\\');
            break;
        }
        if (*it == L'"') {
            line.append(backslashes * 2 + 1, L'\\');
        } else {
            line.append(backslashes, L'\\');
        }
        line += *it;
    }
    line += L'"';
}

// This process's environment with `environment` added, as CreateProcessW
// wants it: NAME=value strings, each ending in a NUL, then one more NUL.
std::vector<wchar_t> EnvironmentBlock(
    const std::vector<std::pair<std::string, std::string>>& environment) {
    std::vector<std::wstring> added;
    for (const auto& [name, value] : environment) {
        added.push_back(Widen(name) + L"=" + Widen(value));
    }
    std::vector<wchar_t> block;
    wchar_t* current = GetEnvironmentStringsW();
    for (const wchar_t* entry = current; entry && *entry; entry += std::wcslen(entry) + 1) {
        const std::wstring_view text(entry);
        bool replaced = false;
        for (const auto& [name, value] : environment) {
            // Names are case-insensitive on Windows.
            const std::wstring prefix = Widen(name) + L"=";
            replaced |= text.size() >= prefix.size() &&
                        _wcsnicmp(text.data(), prefix.c_str(), prefix.size()) == 0;
        }
        if (!replaced) {
            block.insert(block.end(), text.begin(), text.end());
            block.push_back(L'\0');
        }
    }
    FreeEnvironmentStringsW(current);
    for (const auto& entry : added) {
        block.insert(block.end(), entry.begin(), entry.end());
        block.push_back(L'\0');
    }
    if (block.empty()) {
        block.push_back(L'\0');
    }
    block.push_back(L'\0');
    return block;
}
}  // namespace

// Windows has no poll() for pipes, so a thread per output reads it and
// queues complete lines for ReadLines().
struct Process::Windows {
    HANDLE process = nullptr;
    // Holds the process and everything it starts, so Kill() reaches them all;
    // closing it kills whatever is left.
    HANDLE job = nullptr;
    bool killed = false;
    std::thread readers[2];
    std::mutex mutex;
    std::condition_variable changed;
    std::vector<Line> lines;
    bool open[2] = {true, true};

    void Read(HANDLE pipe, bool fromStderr) {
        std::string pending;
        char buffer[4096];
        DWORD count = 0;
        // Fails with ERROR_BROKEN_PIPE once every writer has closed it.
        while (ReadFile(pipe, buffer, sizeof buffer, &count, nullptr)) {
            if (count == 0) {
                continue;
            }
            std::lock_guard lock(mutex);
            pending.append(buffer, count);
            TakeLines(pending, fromStderr, lines);
            changed.notify_all();
        }
        CloseHandle(pipe);
        std::lock_guard lock(mutex);
        if (!pending.empty()) {
            lines.push_back({std::move(pending), fromStderr});
        }
        open[fromStderr ? 1 : 0] = false;
        changed.notify_all();
    }
};

Process::~Process() {
    if (windows_ && !reaped_) {
        Kill();
        Wait();
    }
    CloseOutputs();
    if (windows_) {
        CloseHandle(windows_->process);
        if (windows_->job) {
            CloseHandle(windows_->job);
        }
    }
}

bool Process::Start(const std::vector<std::string>& argv,
                    const std::vector<std::pair<std::string, std::string>>& environment,
                    std::string& error) {
    if (argv.empty()) {
        error = "nothing to run";
        return false;
    }
    SECURITY_ATTRIBUTES inheritable{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE outRead = nullptr, outWrite = nullptr, errRead = nullptr, errWrite = nullptr;
    if (!CreatePipe(&outRead, &outWrite, &inheritable, 0)) {
        error = ErrorText(GetLastError());
        return false;
    }
    if (!CreatePipe(&errRead, &errWrite, &inheritable, 0)) {
        error = ErrorText(GetLastError());
        CloseHandle(outRead);
        CloseHandle(outWrite);
        return false;
    }
    // Our ends must not leak into the child.
    SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);
    HANDLE input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               &inheritable, OPEN_EXISTING, 0, nullptr);

    // Only these three are inherited, so a process started at the same time
    // (e.g. by another editor tab) can't keep our pipes open.
    HANDLE inherited[3] = {input, outWrite, errWrite};
    SIZE_T listSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &listSize);
    std::vector<char> listStorage(listSize);
    auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(listStorage.data());
    InitializeProcThreadAttributeList(attributes, 1, 0, &listSize);
    UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited,
                              sizeof inherited, nullptr, nullptr);

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof startup;
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = input;
    startup.StartupInfo.hStdOutput = outWrite;
    startup.StartupInfo.hStdError = errWrite;
    startup.lpAttributeList = attributes;

    std::wstring commandLine;
    for (const auto& argument : argv) {
        AppendArgument(commandLine, Widen(argument));
    }
    std::vector<wchar_t> environmentBlock = EnvironmentBlock(environment);

    // Suspended until it is in the job, so nothing it starts escapes.
    PROCESS_INFORMATION info{};
    const BOOL started =
        input != INVALID_HANDLE_VALUE &&
        CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, TRUE,
                       CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT |
                           EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW,
                       environmentBlock.data(), nullptr, &startup.StartupInfo, &info);
    const DWORD startError = GetLastError();
    DeleteProcThreadAttributeList(attributes);
    if (input != INVALID_HANDLE_VALUE) {
        CloseHandle(input);
    }
    CloseHandle(outWrite);
    CloseHandle(errWrite);
    if (!started) {
        CloseHandle(outRead);
        CloseHandle(errRead);
        error = "couldn't start " + argv[0] + ": " + ErrorText(startError);
        return false;
    }

    auto windows = std::make_unique<Windows>();
    windows->process = info.hProcess;
    windows->job = CreateJobObjectW(nullptr, nullptr);
    if (windows->job) {
        // DIE_ON_UNHANDLED_EXCEPTION: a crash ends the program instead of
        // opening a Windows Error Reporting dialog.
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags =
            JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
        SetInformationJobObject(windows->job, JobObjectExtendedLimitInformation, &limits,
                                sizeof limits);
        if (!AssignProcessToJobObject(windows->job, info.hProcess)) {
            CloseHandle(windows->job);
            windows->job = nullptr;
        }
    }
    ResumeThread(info.hThread);
    CloseHandle(info.hThread);

    Windows* state = windows.get();
    windows->readers[0] = std::thread([state, outRead] { state->Read(outRead, false); });
    windows->readers[1] = std::thread([state, errRead] { state->Read(errRead, true); });
    windows_ = std::move(windows);
    pid_ = static_cast<int>(info.dwProcessId);
    reaped_ = false;
    return true;
}

bool Process::ReadLines(int timeoutMs, std::vector<Line>& lines) {
    if (!windows_) {
        return false;
    }
    Windows& state = *windows_;
    std::unique_lock lock(state.mutex);
    state.changed.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] {
        return !state.lines.empty() || (!state.open[0] && !state.open[1]);
    });
    for (auto& line : state.lines) {
        lines.push_back(std::move(line));
    }
    state.lines.clear();
    return state.open[0] || state.open[1];
}

void Process::Kill() {
    if (windows_ && !reaped_) {
        windows_->killed = true;
        if (windows_->job) {
            TerminateJobObject(windows_->job, 1);
        } else {
            TerminateProcess(windows_->process, 1);
        }
    }
}

Process::ExitStatus Process::Wait() {
    if (!windows_ || reaped_) {
        return status_;
    }
    WaitForSingleObject(windows_->process, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(windows_->process, &code);
    reaped_ = true;
    // Its children may still hold the pipes open; don't wait for them.
    if (windows_->job) {
        TerminateJobObject(windows_->job, 1);
    }
    CloseOutputs();
    if (windows_->killed) {
        status_ = {false, 0, 0};
    } else if ((code & 0xC0000000u) == 0xC0000000u) {
        // An NTSTATUS error code: the program crashed.
        status_ = {false, 0, static_cast<int>(code)};
    } else {
        status_ = {true, static_cast<int>(code), 0};
    }
    return status_;
}

void Process::CloseOutputs() {
    // The reader threads close the pipes when they reach the end.
    if (windows_) {
        for (auto& reader : windows_->readers) {
            if (reader.joinable()) {
                reader.join();
            }
        }
    }
}

}  // namespace run

#else

#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace run {

Process::~Process() {
    if (pid_ > 0 && !reaped_) {
        Kill();
        Wait();
    }
    CloseOutputs();
}

bool Process::Start(const std::vector<std::string>& argv,
                    const std::vector<std::pair<std::string, std::string>>& environment,
                    std::string& error) {
    if (argv.empty()) {
        error = "nothing to run";
        return false;
    }
    int outPipe[2];
    int errPipe[2];
    if (pipe(outPipe) != 0) {
        error = std::strerror(errno);
        return false;
    }
    if (pipe(errPipe) != 0) {
        error = std::strerror(errno);
        close(outPipe[0]);
        close(outPipe[1]);
        return false;
    }
    // Our ends must not leak into the child (or into later children).
    fcntl(outPipe[0], F_SETFD, FD_CLOEXEC);
    fcntl(errPipe[0], F_SETFD, FD_CLOEXEC);

    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, outPipe[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, errPipe[1], STDERR_FILENO);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);

    // A process group of its own, so Kill() reaches its children too.
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETPGROUP);
    posix_spawnattr_setpgroup(&attributes, 0);

    std::vector<std::string> envStrings;
    for (char** entry = environ; *entry; ++entry) {
        const std::string_view text(*entry);
        bool replaced = false;
        for (const auto& [name, value] : environment) {
            replaced |= text.starts_with(name + "=");
        }
        if (!replaced) {
            envStrings.emplace_back(text);
        }
    }
    for (const auto& [name, value] : environment) {
        envStrings.push_back(name + "=" + value);
    }
    std::vector<char*> envp;
    for (auto& entry : envStrings) {
        envp.push_back(entry.data());
    }
    envp.push_back(nullptr);

    std::vector<std::string> args = argv;
    std::vector<char*> argp;
    for (auto& arg : args) {
        argp.push_back(arg.data());
    }
    argp.push_back(nullptr);

    pid_t pid = -1;
    const int result =
        posix_spawnp(&pid, argp[0], &actions, &attributes, argp.data(), envp.data());
    posix_spawn_file_actions_destroy(&actions);
    posix_spawnattr_destroy(&attributes);
    close(outPipe[1]);
    close(errPipe[1]);
    if (result != 0) {
        close(outPipe[0]);
        close(errPipe[0]);
        error = "couldn't start " + argv[0] + ": " + std::strerror(result);
        return false;
    }
    pid_ = pid;
    stdout_ = outPipe[0];
    stderr_ = errPipe[0];
    reaped_ = false;
    return true;
}

bool Process::ReadLines(int timeoutMs, std::vector<Line>& lines) {
    if (stdout_ < 0 && stderr_ < 0) {
        return false;
    }
    pollfd fds[2] = {{stdout_, POLLIN, 0}, {stderr_, POLLIN, 0}};
    if (poll(fds, 2, timeoutMs) <= 0) {
        return true;
    }
    for (int i = 0; i < 2; ++i) {
        int& fd = i == 0 ? stdout_ : stderr_;
        std::string& pending = i == 0 ? pendingOut_ : pendingErr_;
        if (fd < 0 || !(fds[i].revents & (POLLIN | POLLHUP | POLLERR))) {
            continue;
        }
        char buffer[4096];
        const ssize_t count = read(fd, buffer, sizeof buffer);
        if (count > 0) {
            pending.append(buffer, static_cast<std::size_t>(count));
            TakeLines(pending, i == 1, lines);
        } else if (count == 0 || (errno != EINTR && errno != EAGAIN)) {
            close(fd);
            fd = -1;
            if (!pending.empty()) {
                lines.push_back({pending, i == 1});
                pending.clear();
            }
        }
    }
    return stdout_ >= 0 || stderr_ >= 0;
}

void Process::Kill() {
    if (pid_ > 0 && !reaped_) {
        ::kill(-pid_, SIGKILL);
    }
}

Process::ExitStatus Process::Wait() {
    if (pid_ <= 0 || reaped_) {
        return status_;
    }
    int raw = 0;
    while (waitpid(pid_, &raw, 0) < 0 && errno == EINTR) {
    }
    reaped_ = true;
    // Its children may still hold the pipes open; don't wait for them.
    ::kill(-pid_, SIGKILL);
    CloseOutputs();
    if (WIFEXITED(raw)) {
        status_ = {true, WEXITSTATUS(raw), 0};
    } else if (WIFSIGNALED(raw)) {
        status_ = {false, 0, WTERMSIG(raw)};
    }
    return status_;
}

void Process::CloseOutputs() {
    if (stdout_ >= 0) {
        close(stdout_);
        stdout_ = -1;
    }
    if (stderr_ >= 0) {
        close(stderr_);
        stderr_ = -1;
    }
}

}  // namespace run

#endif

namespace run {
bool RunAndCollect(const std::vector<std::string>& argv, std::vector<Process::Line>& lines,
                   Process::ExitStatus& status, std::string& error) {
    Process process;
    if (!process.Start(argv, {}, error)) {
        return false;
    }
    while (process.ReadLines(1000, lines)) {
    }
    status = process.Wait();
    return true;
}
}  // namespace run
