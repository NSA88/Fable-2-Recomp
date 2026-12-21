#!/usr/bin/env python3
"""Prepare the pinned ReXGlue SDK for N7 without staging or discarding edits."""

import argparse
import hashlib
from pathlib import Path
import re
import subprocess
import sys


HERE = Path(__file__).resolve().parent
PROJECT = HERE.parent
SUBMODULE = "thirdparty/rexglue-sdk"
SDK = PROJECT / SUBMODULE
REVISION = "bc85af4a544709b3d87d12099332e4671c511224"
PATCH_SHA256 = "698c46321aa41a2d12e6ef6870d6018350d91a7953484a7bacc37cb825f61990"
GENERATOR = "tools/generate_terrain_tess_simd.py"
TERRAIN = "src/graphics/fable2/fable2_terrain_tess_vs_simd.inc"


def git(root: Path, *args: str, data: bytes | None = None) -> str:
    result = subprocess.run(
        ["git", "--no-optional-locks", *args], cwd=root,
        input=data, stdout=subprocess.PIPE, check=True,
    )
    return result.stdout.decode("utf-8", errors="replace").rstrip("\n")


def check_checkout() -> None:
    pin = git(PROJECT, "ls-tree", "HEAD", "--", SUBMODULE)
    if pin != f"160000 commit {REVISION}\t{SUBMODULE}":
        raise RuntimeError("The project does not pin the expected N7 SDK revision.")
    if not (SDK / ".git").exists() or SDK.resolve() != SDK:
        raise RuntimeError("Run git submodule update --init --recursive in a fresh checkout.")
    if Path(git(SDK, "rev-parse", "--show-toplevel")).resolve() != SDK:
        raise RuntimeError("Expected a separate SDK checkout at " + SUBMODULE)
    if git(SDK, "rev-parse", "HEAD") != REVISION:
        raise RuntimeError("Expected SDK commit " + REVISION + ". No files changed.")


def verify_files(paths: list[str], expected: list[str]) -> None:
    # A reverse apply check alone misses local edits outside patch hunks.
    actual = git(SDK, "hash-object", "--no-filters", "--", *paths).splitlines()
    if actual != expected:
        raise RuntimeError("SDK files differ from N7. Keep your changes and use a clean checkout.")


def prepare(check_only: bool) -> None:
    check_checkout()
    # Windows may check out the patch with CRLF. Apply the same bytes we verify.
    patch = (HERE / "rexglue-sdk.patch").read_bytes().replace(b"\r\n", b"\n")
    if hashlib.sha256(patch).hexdigest() != PATCH_SHA256:
        raise RuntimeError("Unexpected rexglue-sdk.patch checksum.")
    text = patch.decode("utf-8")
    paths = re.findall(r"^diff --git a/(\S+) b/\1$", text, re.MULTILINE)
    expected = re.findall(r"^index [0-9a-f]{40}\.\.([0-9a-f]{40})", text, re.MULTILINE)
    if len(paths) != len(expected) or GENERATOR not in paths:
        raise RuntimeError("Expected a full-index patch including the terrain generator.")
    for name in [*paths, TERRAIN]:
        if (SDK / name).resolve() != SDK / name:
            raise RuntimeError("Unexpected link at " + name)

    status = git(SDK, "status", "--porcelain=v1", "--no-renames", "--untracked-files=all",
                 "--ignore-submodules=none", "-z")
    dirty = False
    for entry in filter(None, status.split("\0")):
        if entry == "?? " + TERRAIN:
            continue
        if entry[:2] not in (" M", "??") or entry[3:] not in paths:
            raise RuntimeError("Unexpected SDK changes. Preserve them before proceeding. " + entry)
        dirty = True

    if not dirty:
        if check_only:
            raise RuntimeError("SDK has not been prepared. Run python -B n7/prepare_sdk.py.")
        git(SDK, "apply", "--check", "-", data=patch)
        git(SDK, "apply", "-", data=patch)
    verify_files(paths, expected)
    generator = [sys.executable, "-I", "-B", GENERATOR]
    if not (SDK / TERRAIN).exists():
        if check_only:
            raise RuntimeError("Missing terrain include. Run python -B n7/prepare_sdk.py.")
        subprocess.run(generator, cwd=SDK, check=True)
    # Never overwrite an existing include, even if it is untracked.
    subprocess.run([*generator, "--check"], cwd=SDK, check=True)
    print(f"N7 SDK verified at {REVISION} ({len(paths)} files and terrain include).")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="Verify without modifying the SDK.")
    options = parser.parse_args()
    try:
        if sys.version_info < (3, 10):
            raise RuntimeError("N7 requires Python 3.10 or later.")
        prepare(options.check)
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"N7 SDK preparation failed. {error}\n")
