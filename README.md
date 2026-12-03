# mplusplus

M++ (bundled with the M++ Editor) is a work-in-progress programming language written in c++ that combines the visibility of LaTeX with the functionality of raw code.

See the [project UML diagram](UML.md) for the editor and math-node structure.

## Usage

With a file open, use **Ctrl + + / -** (**Cmd + + / -** on macOS) to increase or
decrease the document text size. **Ctrl/Cmd + 0** resets it. The `=` key also
zooms in without Shift; keypad `+` and `-` work too. Zoom ranges from 50% to 200%
and is remembered per open tab. Menus, tabs, popups, and terminal text keep their
normal size. You can also use **View → Zoom In / Zoom Out** in the menu bar.

Use **Ctrl+R** (**Cmd+R** on macOS) to run the active document, just like **Run → Run**.

The editor opens without a compiler. Run automatically checks `CXX`, a previously
selected compiler, your PATH, and common Windows MinGW locations. If none is
found, a setup dialog offers **Choose compiler**, **Retry**, and **Installation
help**. Choosing a compiler checks that it can compile and link C++20, remembers
the path, and retries Run. No compiler is downloaded automatically.

On macOS, install Apple's Command Line Tools with `xcode-select --install`.
On Windows, install [w64devkit](https://github.com/skeeto/w64devkit/releases) or
MinGW-w64 and select `bin/g++.exe`. On Linux, install `g++` or `clang++` with your
package manager. The selected compiler is saved under your user configuration
directory (`Application Support/mplusplus` on macOS, `%APPDATA%/mplusplus` on
Windows, or `$XDG_CONFIG_HOME/mplusplus` / `~/.config/mplusplus` on Linux).

### Flags
- ```--debug | --d``` = Run the program in debug mode.

## Dependencies

- [raylib](https://www.raylib.com/) 5.5 (CMake downloads and builds it automatically)
- [clay](https://github.com/nicbarker/clay) 0.14 (vendored in `src/lib/clay.h`)
- [Native File Dialog - Extended](https://github.com/btzy/nativefiledialog-extended) 1.2.1

## Releases

After committing and pushing the workflow, open **Actions → Release → Run
workflow**. Select the branch to release and enter its **title**, **tag**
(for example `v0.1.0`), and Markdown **description**. The workflow builds and checks
both platforms before publishing a new GitHub release. A tag already pointing
elsewhere or an existing release fails validation instead of being overwritten.

Release assets:

- `M++-windows-x86_64.exe`: one self-extracting executable for Windows 10/11 x64.
  It stores the editor and resources in a versioned folder under
  `%LOCALAPPDATA%/mplusplus/portable`; no installer or administrator access is needed.
- `M++-macOS-universal.zip`: one `M++.app` for Apple Silicon and Intel, macOS 14+.
  Fonts, help, runtime headers, and licenses are inside the app bundle.
- `M++-source.zip`: the repository source at the exact commit used for the binaries.
- `SHA256SUMS.txt`: checksums for all three downloads.

Editor libraries and the Windows C++ runtime are statically linked. A separately
installed C++ compiler is needed only for Run, with the setup flow described
above. The macOS app is ad-hoc signed; Developer ID signing and notarization are
not configured. The workflow uses only `GITHUB_TOKEN`, with write permission
limited to the final publish job.

To build a portable package locally, configure with `-DMPLUSPLUS_PORTABLE=ON
-DMPLUSPLUS_BUILD_TESTS=OFF`, build, then run `cmake --install <build> --prefix
<stage> --component Runtime` and `python3 packaging/package.py macos --stage
<stage>` (or `windows` on Windows). macOS packaging requires a universal build:
`'-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64' -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0`.
Run the release helper checks with `python3 -m unittest discover -s packaging -p 'test_*.py'`.
Packaging checks dependencies and runs `--check-package` from a temporary
directory, including an actual Eigen/Boost program, before creating release assets.

## Building

You need CMake 3.20+ and a C++20 compiler (GCC 10+, Clang 12+, or Visual Studio 2022).
M++ includes an automated build script ```build.sh``` that compiles and runs the program.

```sh
cmake --preset debug          # or: cmake --preset release
cmake --build --preset debug
./build/debug/mplusplus       # Windows (Visual Studio generator): build\debug\Debug\mplusplus.exe
```

Without presets:

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

## Testing

Unit tests use [GoogleTest](https://github.com/google/googletest). CMake uses a system install if it finds one, otherwise it downloads it.

```sh
./test.sh                 # build and run every test
./test.sh -R Parser       # only tests whose name matches "Parser"
```

Or with presets/CMake directly: `ctest --test-dir build --output-on-failure`.
Tests can be turned off with `-DMPLUSPLUS_BUILD_TESTS=OFF`.

Tests live in `tests/`. To add some, create a `tests/<feature>_test.cpp` file. CMake picks up any `*_test.cpp` automatically.
Test code links against `mplusplus_core` (the parser, math nodes and file handling), so tests never open a window.
Anything that should be testable belongs in `mplusplus_core` rather than in the app's raylib/UI code.
`tests/test_helpers.h` has `test::ParseAndDescribe` and `test::RoundTrip` for checking parser output, for example:

```cpp
TEST(Parser, Fraction) {
    EXPECT_EQ(test::ParseAndDescribe("\\frac{a}{b}"), R"(frac(line(text("a")), line(text("b"))))");
}
```

### Platform notes

- **Linux:** raylib needs the X11/Wayland and OpenGL headers. On Debian/Ubuntu:
  `sudo apt install libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev libgl1-mesa-dev libwayland-dev libxkbcommon-dev`.
  On Arch: `sudo pacman -S libx11 libxrandr libxinerama libxcursor libxi mesa wayland libxkbcommon`.
- **macOS:** install the Xcode command line tools (`xcode-select --install`) and CMake (`brew install cmake`).
- **Windows:** open the folder in Visual Studio 2022 (it reads `CMakePresets.json`), or run the commands above from a Developer PowerShell.

