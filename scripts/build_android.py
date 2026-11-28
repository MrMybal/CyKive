#!/usr/bin/env python3
"""Cross-compile CyKive for Android ARM64 (arm64-v8a) using Android NDK."""

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main() -> int:
    parser = argparse.ArgumentParser(description="Build CyKive for Android ARM64")
    parser.add_argument("--ndk", default=os.environ.get("ANDROID_NDK_HOME") or os.environ.get("ANDROID_NDK_ROOT"))
    parser.add_argument("--api", default="28")
    parser.add_argument("--abi", default="arm64-v8a")
    parser.add_argument("--build-dir", default="build/android-arm64")
    parser.add_argument("--install-prefix", default="build/install-android-arm64")
    args = parser.parse_args()

    if not args.ndk:
        print("Error: set --ndk or ANDROID_NDK_HOME / ANDROID_NDK_ROOT", file=sys.stderr)
        return 2

    toolchain = Path(args.ndk) / "build" / "cmake" / "android.toolchain.cmake"
    if not toolchain.exists():
        print(f"Error: Android toolchain not found at {toolchain}", file=sys.stderr)
        return 2

    build_dir = ROOT / args.build_dir
    install_dir = (ROOT / args.install_prefix).resolve()

    cmd = [
        "cmake",
        "-S", str(ROOT),
        "-B", str(build_dir),
        f"-DCMAKE_TOOLCHAIN_FILE={toolchain}",
        f"-DANDROID_ABI={args.abi}",
        f"-DANDROID_PLATFORM=android-{args.api}",
        "-DCMAKE_BUILD_TYPE=Release",
        "-DCYKIVE_BUILD_TESTS=OFF",
    ]
    if shutil.which("ninja"):
        cmd.extend(["-G", "Ninja"])

    subprocess.run(cmd, check=True)
    subprocess.run(["cmake", "--build", str(build_dir)], check=True)
    subprocess.run(["cmake", "--install", str(build_dir), "--prefix", str(install_dir)], check=True)
    print(f"[build_android.py] Installed Android {args.abi} artifacts to {install_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
