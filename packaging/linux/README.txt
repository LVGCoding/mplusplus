M++ Editor for Linux x86_64 (including Omarchy)

Extract M++-linux-x86_64.tar.gz, then launch from a terminal:

    cd mplusplus
    ./mplusplus

Keep the whole extracted directory together. The executable locates assets,
fonts, icons, licenses, and runtime/include beside itself, so you can move the
directory anywhere and launch the executable from any working directory.

The editor supports native Wayland and X11. Open/Save dialogs use the desktop's
xdg-desktop-portal service. The C++ runtime, raylib and native-file-dialog code
are linked into the editor. System OpenGL drivers, D-Bus, display libraries,
and glibc 2.39 or newer are required; this is not a fully static executable.
Omarchy supplies the desktop portal and graphics environment.

Running M++ documents also requires a C++20 compiler and standard library
with std::format support. On Omarchy/Arch, install GCC if needed:

    sudo pacman -S --needed gcc

The editor also accepts clang++ or an explicit compiler path via CXX.
No compiler is bundled or downloaded automatically.
