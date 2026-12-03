"""Release checks that never publish or contact GitHub."""

import hashlib
import os
from pathlib import Path
import subprocess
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
        for name in ("M++-windows-x86_64.exe", "M++-macOS-universal.zip", "M++-source.zip"):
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


class DependencyTest(unittest.TestCase):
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
