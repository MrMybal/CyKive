#!/usr/bin/env python3
"""Portable build helper for CyKive."""

import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def find_cmake() -> str:
    found = shutil.which("cmake")
    if found:
        return found
    vs_cmake = Path(
        r"C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
    )
    if vs_cmake.exists():
        return str(vs_cmake)
    raise RuntimeError("cmake not found in PATH or standard VS2022 installation")


def run(cmd: list[str], cwd: Path = ROOT) -> None:
    print(f"[build.py] $ {' '.join(cmd)}")
    subprocess.run(cmd, cwd=str(cwd), check=True)


def main() -> int:
    parser = argparse.ArgumentParser(description="Build CyKive")
    parser.add_argument("--build-dir", default="build/release")
    parser.add_argument("--config", default="Release", choices=["Debug", "Release", "RelWithDebInfo"])
    parser.add_argument("--tests", action="store_true")
    parser.add_argument("--measurements", action="store_true")
    parser.add_argument("--examples", action="store_true")
    parser.add_argument("--cli", action="store_true")
    parser.add_argument("--asan", action="store_true")
    parser.add_argument("--install-prefix", default=None)
    args = parser.parse_args()

    cmake = find_cmake()
    build_dir = ROOT / args.build_dir

    cfg_cmd = [
        cmake,
        "-S", str(ROOT),
        "-B", str(build_dir),
        f"-DCMAKE_BUILD_TYPE={args.config}",
        f"-DCYKIVE_BUILD_TESTS={'ON' if args.tests else 'OFF'}",
        f"-DCYKIVE_BUILD_MEASUREMENTS={'ON' if args.measurements else 'OFF'}",
        f"-DCYKIVE_BUILD_EXAMPLES={'ON' if args.examples else 'OFF'}",
        f"-DCYKIVE_BUILD_CLI={'ON' if args.cli else 'OFF'}",
        f"-DCYKIVE_SANITIZE_ADDRESS={'ON' if args.asan else 'OFF'}",
    ]
    if shutil.which("ninja"):
        cfg_cmd.extend(["-G", "Ninja"])

    run(cfg_cmd)
    run([cmake, "--build", str(build_dir), "--config", args.config])

    if args.install_prefix:
        prefix = (ROOT / args.install_prefix).resolve()
        run([cmake, "--install", str(build_dir), "--prefix", str(prefix)])

    return 0


if __name__ == "__main__":
    sys.exit(main())
