"""Release checks that never publish or contact GitHub."""

import hashlib
import os
from pathlib import Path
import subprocess
import tarfile
import tempfile
import unittest
from unittest.mock import patch

import package
import release


class ReleaseTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        previous = Path.cwd()
        os.chdir(self.temporary.name)
        self.addCleanup(os.chdir, previous)
        self.environment = {
            "RELEASE_TAG": "v1.2.3", "RELEASE_TITLE": 'Title $(touch injected) "quoted"',
            "RELEASE_DESCRIPTION": "First line\n\n- Markdown `code`\n- Unicode: α\n",
            "RELEASE_SHA": "a" * 40, "RUNNER_TEMP": self.temporary.name,
        }
        self.environ = patch.dict(os.environ, self.environment)
        self.environ.start()
        self.addCleanup(self.environ.stop)

    def assets(self):
        Path("dist").mkdir()
        for name in ("M++-windows-x86_64.exe", "M++-macOS-universal.zip",
                     "M++-linux-x86_64.tar.gz", "M++-source.zip"):
            Path("dist", name).write_bytes(name.encode())

    def test_publishes_notes_and_title_as_literal_arguments(self):
        self.assets()
        with patch.object(release, "run") as run:
            release.publish()
        arguments = run.call_args.args
        self.assertEqual(arguments[:4], ("gh", "release", "create", "v1.2.3"))
        self.assertEqual(arguments[arguments.index("--title") + 1], self.environment["RELEASE_TITLE"])
        notes = Path(arguments[arguments.index("--notes-file") + 1])
        self.assertEqual(notes.read_text(), self.environment["RELEASE_DESCRIPTION"])
        self.assertFalse(Path("injected").exists())
        checksums = Path("dist/SHA256SUMS.txt").read_text()
        expected = hashlib.sha256(b"M++-source.zip").hexdigest()
        self.assertIn(expected + "  M++-source.zip", checksums)
        self.assertIn("dist/M++-linux-x86_64.tar.gz", arguments)
        linux_hash = hashlib.sha256(b"M++-linux-x86_64.tar.gz").hexdigest()
        self.assertIn(linux_hash + "  M++-linux-x86_64.tar.gz", checksums)

    def test_missing_assets_prevent_publication(self):
        self.assets()
        Path("dist/M++-windows-x86_64.exe").unlink()
        with patch.object(release, "run") as run:
            with self.assertRaisesRegex(ValueError, "Missing release asset"):
                release.publish()
        self.assertFalse(any(call.args[:2] == ("gh", "release") for call in run.call_args_list))

    def test_option_like_tags_are_rejected(self):
        with patch.dict(os.environ, {"RELEASE_TAG": "--unexpected"}):
            with self.assertRaises(ValueError):
                release.inputs()

    def test_missing_linux_tarball_prevents_publication(self):
        self.assets()
        Path("dist/M++-linux-x86_64.tar.gz").unlink()
        with patch.object(release, "run") as run:
            with self.assertRaisesRegex(ValueError, "Missing release asset"):
                release.publish()
        self.assertFalse(any(call.args[:2] == ("gh", "release") for call in run.call_args_list))


class LinuxPackageTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="mplusplus-linux-package-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.stage = self.root / "stage with spaces"
        self.output = self.root / "dist"
        self.stage.mkdir()
        self.output.mkdir()
        # A header is enough to exercise packaging on macOS/Windows too. The
        # actual readelf/ldd and compile/run checks happen in Linux release CI.
        self.executable = self.stage / "mplusplus"
        self.executable.write_bytes(b"\x7fELF\x02\x01" + bytes(12) + b"\x3e\x00" + b"editor")
        self.executable.chmod(0o755)
        for name in package.REQUIRED:
            file = self.stage / name
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(name.encode())
        (self.stage / "README.txt").write_text("Run ./mplusplus")

    def test_tarball_preserves_resources_permissions_and_checks_relocated_app(self):
        checked = []

        def smoke(executable):
            self.assertTrue(os.access(executable, os.X_OK))
            self.assertEqual(executable.read_bytes(), self.executable.read_bytes())
            for name in package.REQUIRED:
                self.assertEqual((executable.parent / name).read_bytes(), name.encode())
            checked.append(executable)

        with patch.object(package, "check_dependencies") as dependencies, \
                patch.object(package, "smoke_check", side_effect=smoke):
            target = package.linux(self.stage, self.output)
        dependencies.assert_called_once_with(self.executable, "linux")
        self.assertEqual(checked[0], self.executable)
        self.assertEqual(len(checked), 2)
        self.assertNotEqual(checked[1].parent, self.stage)
        with tarfile.open(target, "r:gz") as archive:
            self.assertEqual(archive.getmember("mplusplus/mplusplus").mode & 0o777,
                             self.executable.stat().st_mode & 0o777)
            self.assertIn("mplusplus/assets/icon/mpp.png", archive.getnames())
            self.assertIn("mplusplus/README.txt", archive.getnames())

    def test_wrong_architecture_is_rejected_before_smoke_test(self):
        header = bytearray(self.executable.read_bytes())
        header[18:20] = b"\xb7\x00"  # AArch64
        self.executable.write_bytes(header)
        with patch.object(package, "smoke_check") as smoke:
            with self.assertRaisesRegex(RuntimeError, "x86_64 ELF"):
                package.linux(self.stage, self.output)
        smoke.assert_not_called()

    def test_missing_resources_prevent_packaging(self):
        (self.stage / "runtime/include/mpp/mpp.hpp").unlink()
        with patch.object(package, "smoke_check") as smoke:
            with self.assertRaisesRegex(RuntimeError, "Missing packaged resources"):
                package.linux(self.stage, self.output)
        smoke.assert_not_called()

    @unittest.skipIf(os.name == "nt", "Windows does not enforce Unix execute permissions")
    def test_non_executable_binary_is_rejected(self):
        self.executable.chmod(0o644)
        with self.assertRaisesRegex(RuntimeError, "execute permission"):
            package.linux(self.stage, self.output)


class DependencyTest(unittest.TestCase):
    def linux_result(self, needed, resolved):
        return [
            subprocess.CompletedProcess([], 0, stdout="\n".join(
                f" 0x01 (NEEDED) Shared library: [{library}]" for library in needed)),
            subprocess.CompletedProcess([], 0, stdout=resolved),
        ]

    def test_linux_accepts_resolved_system_dependencies(self):
        result = self.linux_result(["libc.so.6", "libGL.so.1", "libdbus-1.so.3"],
                                   "libc.so.6 => /usr/lib/libc.so.6\n")
        with patch.object(package, "run", side_effect=result):
            package.check_dependencies(Path("mplusplus"), "linux")

    def test_linux_accepts_glibc_dynamic_loader_in_needed_entries(self):
        result = self.linux_result(["libc.so.6", "ld-linux-x86-64.so.2"],
                                   "libc.so.6 => /lib/x86_64-linux-gnu/libc.so.6\n"
                                   "/lib64/ld-linux-x86-64.so.2 (0x00007f0000000000)\n")
        with patch.object(package, "run", side_effect=result):
            package.check_dependencies(Path("mplusplus"), "linux")

    def test_linux_rejects_unresolved_dynamic_loader(self):
        result = self.linux_result(["libc.so.6", "ld-linux-x86-64.so.2"],
                                   "ld-linux-x86-64.so.2 => not found\n")
        with patch.object(package, "run", side_effect=result):
            with self.assertRaisesRegex(RuntimeError, "Unresolved Linux dependencies"):
                package.check_dependencies(Path("mplusplus"), "linux")

    def test_linux_rejects_dynamic_editor_and_cpp_libraries(self):
        for library in ("libraylib.so.550", "libnfd.so.1", "libstdc++.so.6"):
            with self.subTest(library=library):
                result = self.linux_result([library], library + " => /usr/lib/" + library)
                with patch.object(package, "run", side_effect=result):
                    with self.assertRaisesRegex(RuntimeError, "Non-system dynamic dependencies"):
                        package.check_dependencies(Path("mplusplus"), "linux")

    def test_linux_rejects_unresolved_transitive_dependencies(self):
        result = self.linux_result(["libGL.so.1"], "libGLdispatch.so.0 => not found\n")
        with patch.object(package, "run", side_effect=result):
            with self.assertRaisesRegex(RuntimeError, "Unresolved Linux dependencies"):
                package.check_dependencies(Path("mplusplus"), "linux")

    def test_macos_rejects_homebrew_dependencies(self):
        result = subprocess.CompletedProcess([], 0, stdout=(
            "M++:\n\t/usr/lib/libc++.1.dylib (compatibility version 1.0.0)\n"
            "\t/opt/homebrew/lib/libraylib.dylib (compatibility version 5.5.0)\n"))
        with patch.object(package, "run", return_value=result):
            with self.assertRaisesRegex(RuntimeError, "Non-system dynamic dependencies"):
                package.check_dependencies(Path("M++"), "macos")

    def test_windows_rejects_non_static_cpp_runtime(self):
        result = subprocess.CompletedProcess([], 0, stdout=(
            "DLL Name: KERNEL32.dll\nDLL Name: libstdc++-6.dll\n"))
        with patch.object(package, "run", return_value=result):
            with self.assertRaisesRegex(RuntimeError, "libstdc"):
                package.check_dependencies(Path("M++.exe"), "windows")

    def test_windows_accepts_only_system_imports(self):
        result = subprocess.CompletedProcess([], 0, stdout=(
            "DLL Name: KERNEL32.dll\nDLL Name: api-ms-win-crt-runtime-l1-1-0.dll\n"))
        with patch.object(package, "run", return_value=result):
            package.check_dependencies(Path("M++.exe"), "windows")


if __name__ == "__main__":
    unittest.main()
