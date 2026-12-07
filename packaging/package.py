#!/usr/bin/env python3
"""Create and verify the distributable artifacts; uses only Python's standard library."""

import argparse
import hashlib
import os
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parent.parent
REQUIRED = (
    "assets/icon/mpp.png",
    "assets/font/LiberationSans-Regular.ttf",
    "assets/font/LiberationSans-Bold.ttf",
    "assets/font/NotoSansMath-Regular.ttf",
    "assets/doc/help.mpp",
    "runtime/include/mpp/mpp.hpp",
    "runtime/include/Eigen/Core",
    "runtime/include/boost/math/distributions/normal.hpp",
    "licenses/THIRD_PARTY_NOTICES.txt",
    "licenses/LiberationSans-OFL.txt",
    "licenses/raylib.txt",
    "licenses/Boost.txt",
)


def run(*args, **kwargs):
    return subprocess.run([str(arg) for arg in args], check=True, **kwargs)


def check_resources(resources):
    missing = [name for name in REQUIRED if not (resources / name).is_file()]
    if missing:
        raise RuntimeError("Missing packaged resources: " + ", ".join(missing))


def check_dependencies(executable, platform):
    if platform == "macos":
        lines = run("otool", "-L", executable, capture_output=True, text=True).stdout.splitlines()
        libraries = [line.strip().split(" (", 1)[0] for line in lines if line.startswith("\t")]
        unexpected = [lib for lib in libraries if not lib.startswith(("/usr/lib/", "/System/Library/"))]
    elif platform == "linux":
        output = run("readelf", "-d", executable, capture_output=True, text=True).stdout
        libraries = re.findall(r"\(NEEDED\).*?\[([^\]]+)\]", output)
        if not libraries:
            raise RuntimeError("Could not inspect Linux executable dependencies")
        system = {
            "libc.so.6", "libm.so.6", "libpthread.so.0", "libdl.so.2", "librt.so.1",
            # The x86_64 glibc loader can also appear in DT_NEEDED.
            "ld-linux-x86-64.so.2",
            "libGL.so.1", "libOpenGL.so.0", "libGLX.so.0", "libEGL.so.1",
            "libdbus-1.so.3", "libX11.so.6", "libxkbcommon.so.0",
            "libwayland-client.so.0", "libwayland-cursor.so.0", "libwayland-egl.so.1",
        }
        unexpected = [lib for lib in libraries if lib not in system]
        environment = os.environ.copy()
        environment.pop("LD_LIBRARY_PATH", None)
        environment.pop("LD_PRELOAD", None)
        resolved = run("ldd", executable, capture_output=True, text=True, env=environment).stdout
        if "not found" in resolved:
            raise RuntimeError("Unresolved Linux dependencies:\n" + resolved)
    else:
        output = run("objdump", "-p", executable, capture_output=True, text=True).stdout
        libraries = re.findall(r"DLL Name:\s*(\S+)", output, re.IGNORECASE)
        if not libraries:
            raise RuntimeError("Could not inspect Windows executable imports")
        system = {
            "kernel32.dll", "user32.dll", "gdi32.dll", "shell32.dll", "ole32.dll", "oleaut32.dll",
            "comdlg32.dll", "comctl32.dll", "winmm.dll", "advapi32.dll", "shlwapi.dll", "imm32.dll",
            "version.dll", "setupapi.dll", "ws2_32.dll", "bcrypt.dll", "ntdll.dll", "msvcrt.dll",
            "ucrtbase.dll", "dwmapi.dll", "rpcrt4.dll", "propsys.dll", "opengl32.dll", "shcore.dll",
            "secur32.dll", "combase.dll", "crypt32.dll", "winspool.drv",
        }
        unexpected = [lib for lib in libraries if lib.lower() not in system and
                      not lib.lower().startswith(("api-ms-win-", "ext-ms-win-"))]
    if unexpected:
        raise RuntimeError("Non-system dynamic dependencies: " + ", ".join(unexpected))


def smoke_check(executable):
    environment = os.environ.copy()
    # A build folder override must not hide missing packaged headers.
    environment.pop("MPP_RUNTIME_INCLUDE_DIR", None)
    with tempfile.TemporaryDirectory(prefix="mplusplus-package-check-") as temporary:
        environment["XDG_CACHE_HOME"] = str(Path(temporary) / "cache")
        environment["XDG_CONFIG_HOME"] = str(Path(temporary) / "config")
        if sys.platform == "win32":
            environment["LOCALAPPDATA"] = str(Path(temporary) / "local")
        run(executable.resolve(), "--check-package", cwd=temporary, env=environment, timeout=180)


def windows(stage, output, work):
    check_resources(stage)
    check_dependencies(stage / "mplusplus.exe", "windows")
    work.mkdir(parents=True, exist_ok=True)
    payload = work / "payload.zip"
    with zipfile.ZipFile(payload, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for file in sorted(stage.rglob("*")):
            if file.is_file():
                archive.write(file, file.relative_to(stage).as_posix())
    identity = hashlib.sha256(payload.read_bytes()).hexdigest()[:16]
    launcher_build = work / "launcher"
    run("cmake", "-S", ROOT / "packaging/windows", "-B", launcher_build, "-G", "Ninja",
        "-DCMAKE_BUILD_TYPE=Release", f"-DMPP_PAYLOAD={payload.resolve()}",
        f"-DMPP_PACKAGE_ID={identity}")
    run("cmake", "--build", launcher_build, "--config", "Release", "--parallel", "4")
    executable = launcher_build / "bin/M++.exe"
    check_dependencies(executable, "windows")
    target = output / "M++-windows-x86_64.exe"
    shutil.copy2(executable, target)
    # Test the actual self-extracting artifact, not just the staged editor.
    smoke_check(target)
    return target


def macos(stage, output):
    bundle = stage / "M++.app"
    executable = bundle / "Contents/MacOS/M++"
    check_resources(bundle / "Contents/Resources")
    with (bundle / "Contents/Info.plist").open("rb") as file:
        metadata = plistlib.load(file)
    if (metadata.get("CFBundleIconFile") != "mpp.icns" or
            not (bundle / "Contents/Resources/mpp.icns").is_file()):
        raise RuntimeError("Missing macOS bundle icon or CFBundleIconFile entry")
    architectures = set(run("lipo", "-archs", executable,
                            capture_output=True, text=True).stdout.split())
    if not {"arm64", "x86_64"}.issubset(architectures):
        raise RuntimeError("The macOS app must include both arm64 and x86_64")
    check_dependencies(executable, "macos")
    run("codesign", "--force", "--deep", "--sign", "-", "--timestamp=none", bundle)
    run("codesign", "--verify", "--deep", "--strict", bundle)
    smoke_check(executable)
    target = output / "M++-macOS-universal.zip"
    run("ditto", "-c", "-k", "--sequesterRsrc", "--keepParent", bundle, target)
    # Verify the distributed archive preserves the app and executable bits.
    with tempfile.TemporaryDirectory(prefix="mplusplus-unzip-check-") as temporary:
        run("ditto", "-x", "-k", target.resolve(), temporary)
        unpacked = Path(temporary) / "M++.app"
        run("codesign", "--verify", "--deep", "--strict", unpacked)
        smoke_check(unpacked / "Contents/MacOS/M++")
    return target


def linux(stage, output):
    executable = stage / "mplusplus"
    with executable.open("rb") as file:
        header = file.read(20)
    # ELF64, little endian, AMD x86-64; don't mislabel an ARM or macOS build.
    if len(header) != 20 or header[:6] != b"\x7fELF\x02\x01" or header[18:20] != b"\x3e\x00":
        raise RuntimeError("The Linux package requires an x86_64 ELF executable")
    if not os.access(executable, os.X_OK):
        raise RuntimeError("The Linux executable is missing execute permission")
    check_resources(stage)
    if not (stage / "README.txt").is_file():
        raise RuntimeError("Missing Linux launch instructions: README.txt")
    check_dependencies(executable, "linux")
    smoke_check(executable)
    target = output / "M++-linux-x86_64.tar.gz"
    with tarfile.open(target, "w:gz") as archive:
        archive.add(stage, arcname="mplusplus")
    # Check the distributed archive, including execute permissions and resources
    # after relocation, rather than relying on the original build directory.
    with tempfile.TemporaryDirectory(prefix="mplusplus-untar-check-") as temporary:
        with tarfile.open(target, "r:gz") as archive:
            archive.extractall(temporary, filter="data")
        unpacked = Path(temporary) / "mplusplus"
        check_resources(unpacked)
        if not os.access(unpacked / "mplusplus", os.X_OK):
            raise RuntimeError("The Linux archive lost executable permissions")
        smoke_check(unpacked / "mplusplus")
    return target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platform", choices=("windows", "macos", "linux"))
    parser.add_argument("--stage", type=Path, required=True)
    parser.add_argument("--output", type=Path, default=Path("dist"))
    parser.add_argument("--work", type=Path, default=Path("build/package"))
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    if args.platform == "windows":
        artifact = windows(args.stage.resolve(), args.output.resolve(), args.work.resolve())
    elif args.platform == "macos":
        artifact = macos(args.stage.resolve(), args.output.resolve())
    else:
        artifact = linux(args.stage.resolve(), args.output.resolve())
    print(f"Created and checked {artifact}")


if __name__ == "__main__":
    main()
