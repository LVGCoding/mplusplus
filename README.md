# mplusplus

M++ (bundled with the M++ Editor) is a work-in-progress programming language written in c++ that combines the visibility of LaTeX with the functionality of raw code.

See the [project UML diagram](UML.md) for the editor and math-node structure.

## Installing
Pre-compiled portable builds for Windows, macOS, and Linux x86_64 (including
Omarchy) are produced by the Release GitHub Actions workflow and attached to
[Releases](https://github.com/LVGCoding/mplusplus/releases). A C++ compiler is
needed for the editor to be able to run M++ files.

For Linux, extract `M++-linux-x86_64.tar.gz`, then run:

```sh
tar -xzf M++-linux-x86_64.tar.gz
./mplusplus/mplusplus
```

Keep the extracted folder together; it includes the app's icons, fonts, help,
runtime headers, and licenses. The Linux build supports Wayland and X11 and
uses desktop portals for file dialogs. It requires system OpenGL, D-Bus, and
glibc 2.39+ (Ubuntu 24.04 or newer, or a current Omarchy/Arch system). On
Omarchy/Arch, `sudo pacman -S --needed gcc` installs the compiler needed to run
M++ documents.

## Running Scripts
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

CMake build directories contain paths and compiler settings specific to the
machine that created them. After moving the project or switching operating
systems, use a new build directory (for example, `cmake -B build/macos`) or
remove the old build directory before configuring again.

## Testing

Unit tests use [GoogleTest](https://github.com/google/googletest). CMake uses a system install if it finds one, otherwise it downloads it.
To bypass an incompatible system GoogleTest installation, configure with
`-DCMAKE_DISABLE_FIND_PACKAGE_GTest=ON` to use the pinned source version instead.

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
  Linux portable builds enable Wayland and X11 and use desktop portals. Also
  install `libdbus-1-dev` and `pkg-config` on Debian/Ubuntu, or `dbus` and
  `pkgconf` on Arch. Development builds use GTK3 dialogs by default and need
  `libgtk-3-dev` on Debian/Ubuntu or `gtk3` on Arch.
- **macOS:** install the Xcode command line tools (`xcode-select --install`) and CMake (`brew install cmake`).
- **Windows:** open the folder in Visual Studio 2022 (it reads `CMakePresets.json`), or run the commands above from a Developer PowerShell.

