#!/usr/bin/env python3
"""Installs CyKive, with the CySkalyr schema adapter (CYKIVE_WITH_CYSKALYR=ON), into the official
prefixes of this checkout, mirroring the prefixes of the sibling CySkalyr / CySokl packages:

  build/install                      Windows, against CySkalyr/CySokl build/install (static)
  build/install-shared               Windows, against build/install-shared (DLLs)
  build/install-linux                Linux (WSL on Windows), against build/install-linux
  build/install-linux-shared         Linux, against build/install-linux-shared
  build/install-android-arm64-v8a    Android arm64-v8a (NDK), against build/install-android-arm64-v8a

CyKive itself is a static library in every prefix; "-shared" means the prefix is validated against
the shared CySkalyr / CySokl packages (the adapter is header-only and links CySkalyr::CySkalyr).

An official prefix is never deleted: each variant is installed into <prefix>.staging, the installed
package is verified there (tests/consumer/CySkalyrAdapter is configured with the expected version,
built with warnings as errors and run; Android: built only), and only then are the staged files copied over the official
prefix one by one. Files present only in the official prefix are listed, not removed.

Usage: python scripts/install_prefixes.py [--only windows-static,windows-shared,linux,linux-shared,android]
"""

from __future__ import annotations

import argparse
import importlib.util
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
_spec = importlib.util.spec_from_file_location("cykive_ci", Path(__file__).with_name("ci.py"))
ci = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ci)  # type: ignore[union-attr]

CONSUMER = ROOT / "tests" / "consumer" / "CySkalyrAdapter"
BASE_OPTIONS = ["-DCMAKE_BUILD_TYPE=Release", "-DCYKIVE_WITH_CYSKALYR=ON", "-DCYKIVE_BUILD_TESTS=OFF",
                "-DCYKIVE_BUILD_EXAMPLES=OFF", "-DCYKIVE_BUILD_CLI=OFF", "-DCYKIVE_BUILD_MEASUREMENTS=OFF"]
# The consumer fails to configure when the installed package announces another version to CMake.
EXPECTED = f"-DCYKIVE_EXPECTED_VERSION={ci.project_version()}"


class Failure(Exception):
    pass


def deps(name: str) -> tuple[Path, Path]:
    sk = ci.sibling_prefix("CySkalyr", name)
    so = ci.sibling_prefix("CySokl", name)
    if sk is None or so is None:
        raise Failure(f"sibling packages build/{name} of CySkalyr / CySokl not found")
    return sk, so


def promote(staging: Path, official: Path) -> str:
    """Copies every staged file over the official prefix (never deletes anything)."""
    copied = 0
    for src in sorted(p for p in staging.rglob("*") if p.is_file()):
        dst = official / src.relative_to(staging)
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)
        copied += 1
    staged = {p.relative_to(staging) for p in staging.rglob("*") if p.is_file()}
    extra = sorted(str(p.relative_to(official)) for p in official.rglob("*")
                   if p.is_file() and p.relative_to(official) not in staged)
    note = f"; {len(extra)} older file(s) only in the official prefix kept: {', '.join(extra[:5])}" if extra else ""
    return f"{copied} files installed into {official.relative_to(ROOT)}{note}"


def fresh_staging(name: str) -> Path:
    staging = BUILD / f"{name}.staging"
    if staging.exists():
        shutil.rmtree(staging)  # the staging copy is ours, never an official prefix
    return staging


def windows_variant(name: str, deps_name: str, shared: bool) -> str:
    if not ci.IS_WINDOWS:
        raise Failure("Windows only")
    sk, so = deps(deps_name)
    staging = fresh_staging(name)
    bdir = BUILD / f"prefix-{name}"
    prefix_path = f"{sk.as_posix()};{so.as_posix()}"
    ci.run(["cmake", "-S", str(ROOT), "-B", str(bdir), "-G", "Ninja", *BASE_OPTIONS,
            f"-DCMAKE_PREFIX_PATH={prefix_path}"], env_msvc=True)
    ci.run(["cmake", "--build", str(bdir)], env_msvc=True)
    ci.run(["cmake", "--install", str(bdir), "--prefix", str(staging)], env_msvc=True)
    cdir = BUILD / f"consumer-{name}"
    ci.run(["cmake", "-S", str(CONSUMER), "-B", str(cdir), "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
            f"-DCMAKE_PREFIX_PATH={staging.as_posix()};{prefix_path}", EXPECTED], env_msvc=True)
    ci.run(["cmake", "--build", str(cdir)], env_msvc=True)
    env = None
    if shared:
        env = {"PATH": f"{sk / 'bin'};{so / 'bin'};{os.environ.get('PATH', '')}"}
    out = ci.run([str(cdir / "cykive_cyskalyr_consumer.exe")], extra_env=env)
    if "OK" not in out:
        raise Failure(out)
    return promote(staging, BUILD / name)


def linux_variant(name: str, deps_name: str, shared: bool) -> str:
    # No LD_LIBRARY_PATH even for the shared packages: since CySkalyr 0.7.0, libcyskalyr.so carries
    # a run path to its CySokl, and CMake gives the consumer a run path to libcyskalyr.so.
    distro = ci.wsl_distro() if ci.IS_WINDOWS else None
    sk, so = deps(deps_name)
    staging = fresh_staging(name)
    path = ci.to_wsl_path if ci.IS_WINDOWS else (lambda p: p.as_posix())
    script = f"""set -e
B=$HOME/cykive-prefix/{name}
rm -rf "$B"
cmake -S {path(ROOT)} -B $B/build -G Ninja {' '.join(BASE_OPTIONS)} "-DCMAKE_PREFIX_PATH={path(sk)};{path(so)}" >/dev/null
cmake --build $B/build
cmake --install $B/build --prefix {path(staging)} >/dev/null
cmake -S {path(CONSUMER)} -B $B/consumer -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH={path(staging)};{path(sk)};{path(so)}" {EXPECTED} >/dev/null
cmake --build $B/consumer
env -u LD_LIBRARY_PATH $B/consumer/cykive_cyskalyr_consumer
"""
    if ci.IS_WINDOWS:
        if not distro:
            raise Failure("no WSL distribution")
        BUILD.mkdir(exist_ok=True)
        sh = BUILD / f"prefix-{name}.sh"
        sh.write_bytes(script.encode("utf-8"))
        res = subprocess.run(["wsl", "-d", distro, "--", "bash", "-l", ci.to_wsl_path(sh)], capture_output=True,
                             text=True, errors="replace")
    else:
        res = subprocess.run(["bash", "-c", script], capture_output=True, text=True, errors="replace")
    out = (res.stdout + res.stderr).replace("\r", "")
    if res.returncode != 0 or "cykive_cyskalyr_consumer: OK" not in out:
        raise Failure("\n".join(out.splitlines()[-30:]))
    warns = [l for l in out.splitlines() if "warning:" in l]
    if warns:
        raise Failure("warnings:\n" + "\n".join(warns[:10]))
    return promote(staging, BUILD / name)


def android_variant() -> str:
    name = "install-android-arm64-v8a"
    ndk = ci.find_ndk()
    if ndk is None:
        raise Failure("Android NDK not found")
    sk, so = deps(name)
    toolchain = (ndk / "build" / "cmake" / "android.toolchain.cmake").as_posix()
    android = [f"-DCMAKE_TOOLCHAIN_FILE={toolchain}", "-DANDROID_ABI=arm64-v8a", "-DANDROID_PLATFORM=android-28",
               f"-DCySkalyr_DIR={(sk / 'lib' / 'cmake' / 'CySkalyr').as_posix()}",
               f"-DCySokl_DIR={(so / 'lib' / 'cmake' / 'CySokl').as_posix()}"]
    staging = fresh_staging(name)
    bdir = BUILD / f"prefix-{name}"
    ci.run(["cmake", "-S", str(ROOT), "-B", str(bdir), "-G", "Ninja", *BASE_OPTIONS, *android], env_msvc=True)
    ci.run(["cmake", "--build", str(bdir)], env_msvc=True)
    ci.run(["cmake", "--install", str(bdir), "--prefix", str(staging)], env_msvc=True)
    cdir = BUILD / f"consumer-{name}"
    ci.run(["cmake", "-S", str(CONSUMER), "-B", str(cdir), "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", *android,
            f"-DCyKive_DIR={(staging / 'lib' / 'cmake' / 'CyKive').as_posix()}", EXPECTED], env_msvc=True)
    ci.run(["cmake", "--build", str(cdir)], env_msvc=True)
    if not (cdir / "cykive_cyskalyr_consumer").exists():
        raise Failure("Android consumer not built")
    return promote(staging, BUILD / name) + " (consumer built, not run)"


VARIANTS = {
    "windows-static": lambda: windows_variant("install", "install", shared=False),
    "windows-shared": lambda: windows_variant("install-shared", "install-shared", shared=True),
    "linux": lambda: linux_variant("install-linux", "install-linux", shared=False),
    "linux-shared": lambda: linux_variant("install-linux-shared", "install-linux-shared", shared=True),
    "android": android_variant,
}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--only", default="")
    args = parser.parse_args()
    only = {v for v in args.only.split(",") if v}
    failed = False
    for name, fn in VARIANTS.items():
        if only and name not in only:
            continue
        print(f"[install] {name} ...", flush=True)
        try:
            print(f"[install] {name}: OK - {fn()}", flush=True)
        except (Failure, RuntimeError, ci.Skip) as e:  # report and keep the official prefix untouched
            failed = True
            print(f"[install] {name}: FAILED (official prefix untouched)\n{e}", flush=True)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
