#!/usr/bin/env python3
"""Regenerate committed app icons on macOS using sips and iconutil.

Normal builds use the generated files and need no image conversion tools.
"""

from pathlib import Path
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
ICONS = ROOT / "packaging/icons"


def resize(source, destination, size):
    subprocess.run(["sips", "--resampleHeightWidth", str(size), str(size),
                    str(source), "--out", str(destination)], check=True,
                   stdout=subprocess.DEVNULL)


def main():
    source = ICONS / "mpp.png"
    mac_source = ICONS / "mpp-mac.png"
    runtime = ROOT / "assets/icon/mpp.png"
    runtime.parent.mkdir(parents=True, exist_ok=True)
    resize(source, runtime, 512)

    with tempfile.TemporaryDirectory(prefix="mplusplus-icons-") as temporary:
        work = Path(temporary)
        # ICO stores a directory of images; PNG frames preserve full alpha.
        frames = []
        for size in (16, 24, 32, 48, 64, 128, 256):
            image = work / f"windows-{size}.png"
            resize(source, image, size)
            frames.append((size, image.read_bytes()))
        offset = 6 + 16 * len(frames)
        directory = bytearray(struct.pack("<HHH", 0, 1, len(frames)))
        for size, data in frames:
            directory.extend(struct.pack("<BBBBHHII", size % 256, size % 256,
                                         0, 0, 1, 32, len(data), offset))
            offset += len(data)
        (ICONS / "mpp.ico").write_bytes(directory + b"".join(data for _, data in frames))

        iconset = work / "mpp.iconset"
        iconset.mkdir()
        for size in (16, 32, 128, 256, 512):
            resize(mac_source, iconset / f"icon_{size}x{size}.png", size)
            resize(mac_source, iconset / f"icon_{size}x{size}@2x.png", size * 2)
        subprocess.run(["iconutil", "--convert", "icns", str(iconset),
                        "--output", str(ICONS / "mpp.icns")], check=True)
    print("Generated Windows ICO, macOS ICNS, and the Windows/Linux window PNG.")


if __name__ == "__main__":
    main()
