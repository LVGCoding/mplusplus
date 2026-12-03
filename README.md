# mplusplus

M++ (bundled with the M++ Editor) is a work-in-progress programming language written in c++ that combines the visibility of LaTeX with the functionality of raw code.

See the [project UML diagram](UML.md) for the editor and math-node structure.

## Installing
Pre-compiled portable executables are available for Windows and macOS in [Releases](https://github.com/LVGCoding/mplusplus/releases). A C++ compiler is needed for the editor to be able to run M++ files.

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

