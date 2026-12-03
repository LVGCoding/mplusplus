#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "miniz.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace fs = std::filesystem;

namespace {
struct Handle {
    HANDLE value;
    ~Handle() { if (value) CloseHandle(value); }
};

fs::path PackageDir() {
    const DWORD size = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (size == 0) throw std::runtime_error("Could not locate Local AppData.");
    std::wstring path(size, L'\0');
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", path.data(), size)) {
        throw std::runtime_error("Could not locate Local AppData.");
    }
    path.resize(size - 1);
    return fs::path(path) / "mplusplus" / "portable" / MPP_PACKAGE_ID;
}

void Extract(const fs::path& destination) {
    const HMODULE module = GetModuleHandleW(nullptr);
    const HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(101), RT_RCDATA);
    const HGLOBAL loaded = resource ? LoadResource(module, resource) : nullptr;
    const void* data = loaded ? LockResource(loaded) : nullptr;
    if (!data) throw std::runtime_error("The portable payload is missing.");
    mz_zip_archive zip{};
    if (!mz_zip_reader_init_mem(&zip, data, SizeofResource(module, resource), 0)) {
        throw std::runtime_error("The portable payload is invalid.");
    }
    struct ZipGuard {
        mz_zip_archive* zip;
        ~ZipGuard() { mz_zip_reader_end(zip); }
    } guard{&zip};
    for (mz_uint i = 0; i < mz_zip_reader_get_num_files(&zip); ++i) {
        mz_zip_archive_file_stat info;
        if (!mz_zip_reader_file_stat(&zip, i, &info)) {
            throw std::runtime_error("Could not read the portable payload.");
        }
        const std::string_view name(info.m_filename);
        const fs::path relative(std::u8string(name.begin(), name.end()));
        if (relative.empty() || relative.is_absolute() || relative.has_root_name()) {
            throw std::runtime_error("Invalid payload path.");
        }
        for (const auto& part : relative) {
            if (part == ".." || part.native().find(L':') != std::wstring::npos) {
                throw std::runtime_error("Invalid payload path.");
            }
        }
        const auto target = destination / relative;
        if (mz_zip_reader_is_file_a_directory(&zip, i)) {
            fs::create_directories(target);
            continue;
        }
        fs::create_directories(target.parent_path());
        size_t size = 0;
        std::unique_ptr<void, decltype(&mz_free)> bytes(
            mz_zip_reader_extract_to_heap(&zip, i, &size, 0), &mz_free);
        if (!bytes) throw std::runtime_error("Could not unpack the portable payload.");
        std::ofstream output(target, std::ios::binary | std::ios::trunc);
        output.write(static_cast<const char*>(bytes.get()), static_cast<std::streamsize>(size));
        output.close();
        if (!output) throw std::runtime_error("Could not write the portable payload.");
    }
    std::ofstream ready(destination / ".ready");
    ready << MPP_PACKAGE_ID;
    ready.close();
    if (!ready) throw std::runtime_error("Could not finish unpacking M++.");
}
}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR arguments, int) {
    const bool checking = arguments &&
        std::wstring_view(arguments).find(L"--check-package") != std::wstring_view::npos;
    try {
        const auto root = PackageDir();
        const std::wstring mutexName = L"Local\\mplusplus-portable-" + root.filename().wstring();
        Handle mutex{CreateMutexW(nullptr, FALSE, mutexName.c_str())};
        if (!mutex.value) throw std::runtime_error("Could not lock the portable package.");
        const DWORD waited = WaitForSingleObject(mutex.value, INFINITE);
        if (waited != WAIT_OBJECT_0 && waited != WAIT_ABANDONED) {
            throw std::runtime_error("Could not lock the portable package.");
        }
        struct MutexGuard {
            HANDLE value;
            ~MutexGuard() { ReleaseMutex(value); }
        };
        const auto executable = root / "mplusplus.exe";
        {
            MutexGuard guard{mutex.value};
            if (!fs::exists(root / ".ready") || !fs::exists(executable)) Extract(root);
        }
        std::wstring command = L"\"" + executable.wstring() + L"\" " +
                               (arguments ? arguments : L"");
        STARTUPINFOW startup{};
        startup.cb = sizeof startup;
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, TRUE,
                            CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
            throw std::runtime_error("Could not start the M++ editor.");
        }
        Handle processHandle{process.hProcess};
        Handle threadHandle{process.hThread};
        WaitForSingleObject(processHandle.value, INFINITE);
        DWORD code = 1;
        GetExitCodeProcess(processHandle.value, &code);
        return static_cast<int>(code);
    } catch (const std::exception& error) {
        if (checking) std::fprintf(stderr, "%s\n", error.what());
        else MessageBoxA(nullptr, error.what(), "M++ could not start", MB_OK | MB_ICONERROR);
        return 1;
    }
}
