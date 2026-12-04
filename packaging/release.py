#!/usr/bin/env python3
"""Validate release inputs and publish the exact commit that the build jobs used."""

import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys


def run(*arguments, **kwargs):
    return subprocess.run(arguments, check=True, text=True, **kwargs)


def inputs():
    values = [os.environ[name] for name in ("RELEASE_TAG", "RELEASE_TITLE", "RELEASE_DESCRIPTION")]
    if any(not value.strip() for value in values):
        raise ValueError("Tag, title and description must all be provided")
    tag, title, description = values
    if tag.startswith("-"):
        raise ValueError("Release tags cannot start with '-'")
    run("git", "check-ref-format", "refs/tags/" + tag)
    return tag, title, description


def validate():
    tag, _, _ = inputs()
    commit = run("git", "rev-parse", "HEAD", capture_output=True).stdout.strip()
    existing = subprocess.run(["git", "rev-parse", "--verify", "refs/tags/" + tag + "^{commit}"],
                              capture_output=True, text=True)
    if existing.returncode == 0 and existing.stdout.strip() != commit:
        raise ValueError("The tag already points to a different commit. Select that ref or use a new tag.")
    if subprocess.run(["gh", "release", "view", tag], capture_output=True).returncode == 0:
        raise ValueError("A release already exists for this tag; it will not be overwritten")
    match = re.search(r"\d+(?:\.\d+){0,2}", tag)
    parts = match.group().split(".") if match else ["0"]
    version = ".".join(parts + ["0"] * (3 - len(parts)))
    with open(os.environ["GITHUB_OUTPUT"], "a", encoding="utf-8") as output:
        output.write(f"sha={commit}\nversion={version}\n")


def publish():
    tag, title, description = inputs()
    artifacts = [Path("dist") / name for name in (
        "M++-windows-x86_64.exe", "M++-macOS-universal.zip",
        "M++-linux-x86_64.tar.gz", "M++-source.zip")]
    for artifact in artifacts:
        if not artifact.is_file() or artifact.stat().st_size == 0:
            raise ValueError(f"Missing release asset: {artifact}")
    checksums = Path("dist/SHA256SUMS.txt")
    checksums.write_text("".join(
        f"{hashlib.sha256(artifact.read_bytes()).hexdigest()}  {artifact.name}\n"
        for artifact in artifacts), encoding="utf-8")
    notes = Path(os.environ["RUNNER_TEMP"]) / "mplusplus-release-notes.md"
    notes.write_text(description, encoding="utf-8")
    run("gh", "release", "create", tag, "--target", os.environ["RELEASE_SHA"],
        "--title", title, "--notes-file", str(notes),
        *[str(artifact) for artifact in artifacts], str(checksums))


if __name__ == "__main__":
    {"validate": validate, "publish": publish}[sys.argv[1]]()
