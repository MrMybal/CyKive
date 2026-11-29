#!/usr/bin/env python3
"""Local CI matrix for CyKive.

Runs every configuration whose toolchain is available on this machine and prints a summary:

  host-release   default compiler, Release, all tests + examples + CLI + benchmarks built
  host-asan      default compiler, Debug + AddressSanitizer (UBSan on GCC/Clang)
  portable-endian  Release with CYKIVE_FORCE_PORTABLE_ENDIAN (runs the big-endian byte-wise paths)
  clang          Clang Release (Windows: LLVM install inside the MSVC environment)
  wsl-gcc        Windows only: GCC in WSL, Release with LZ4/Zstd codecs, then ASan+UBSan
  linux-codecs   Linux only: Release with LZ4/Zstd codecs (if the libraries are installed)
  android        Android NDK arm64-v8a cross-compile (build only)
  android-device opt-in (--android-device): run the android build's tests on a connected adb device
                 (pushed to /data/local/tmp/cykive-ci, removed afterwards)
  fuzz           long property-fuzz run on the host-release build
  libfuzzer      Clang libFuzzer target, time-boxed
  install        scripts/validate.py install + find_package consumer check

Usage: python scripts/ci.py [--only a,b] [--skip a,b] [--fuzz-iterations N] [--libfuzzer-seconds S]
Build trees go to build/ci-<name>. Exit code is non-zero if any executed step failed.
"""

from __future__ import annotations

import argparse
import os
import platform
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
IS_WINDOWS = platform.system() == "Windows"

ALL_OPTIONS = [
    "-DCYKIVE_BUILD_TESTS=ON",
    "-DCYKIVE_BUILD_EXAMPLES=ON",
    "-DCYKIVE_BUILD_CLI=ON",
    "-DCYKIVE_BUILD_MEASUREMENTS=ON",
    "-DCYKIVE_BUILD_BENCHMARKS=ON",
]


class Skip(Exception):
    pass


def find_vcvars() -> Path | None:
    vswhere = Path(os.environ.get("ProgramFiles(x86)", r"C:\Program Files (x86)")) / \
        "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
    if vswhere.exists():
        res = subprocess.run([str(vswhere), "-latest", "-products", "*", "-property", "installationPath"],
                             capture_output=True, text=True)
        if res.returncode == 0 and res.stdout.strip():
            cand = Path(res.stdout.strip().splitlines()[0]) / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
            if cand.exists():
                return cand
    for edition in ("Community", "Professional", "Enterprise", "BuildTools"):
        cand = Path(rf"C:\Program Files\Microsoft Visual Studio\2022\{edition}\VC\Auxiliary\Build\vcvars64.bat")
        if cand.exists():
            return cand
    return None


VCVARS = find_vcvars() if IS_WINDOWS else None


def run(cmd: list[str], *, env_msvc: bool = False, cwd: Path = ROOT, extra_env: dict | None = None) -> str:
    """Runs a command (inside the MSVC environment when requested) and returns its output."""
    env = dict(os.environ, **(extra_env or {}))
    if env_msvc and IS_WINDOWS:
        if VCVARS is None:
            raise Skip("MSVC environment (vcvars64.bat) not found")
        # A real .bat file avoids cmd.exe's nested-quote parsing.
        BUILD.mkdir(exist_ok=True)
        bat = BUILD / "ci-step.bat"
        lines = ["@echo off", f'call "{VCVARS}" >nul 2>&1', subprocess.list2cmdline(cmd), "exit /b %ERRORLEVEL%"]
        bat.write_text("".join(line + chr(13) + chr(10) for line in lines), encoding="utf-8", newline="")
        res = subprocess.run(["cmd", "/d", "/c", str(bat)], cwd=cwd, capture_output=True, text=True,
                             env=env, errors="replace")
    else:
        res = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, env=env, errors="replace")
    out = res.stdout + res.stderr
    if res.returncode != 0:
        tail = "\n".join(out.splitlines()[-40:])
        raise RuntimeError(f"command failed ({res.returncode}): {' '.join(cmd)}\n{tail}")
    return out


def warnings_in(output: str) -> list[str]:
    return sorted({l.strip() for l in output.splitlines() if "warning" in l.lower() and ("warning:" in l or "warning C" in l)})


def cmake_build_test(name: str, options: list[str], *, compiler: str | None = None, test: bool = True,
                     msvc_env: bool = IS_WINDOWS) -> str:
    bdir = BUILD / f"ci-{name}"
    cfg = ["cmake", "-S", str(ROOT), "-B", str(bdir), "-G", "Ninja", *options]
    if compiler:
        cfg.append(f"-DCMAKE_CXX_COMPILER={compiler}")
    run(cfg, env_msvc=msvc_env)
    out = run(["cmake", "--build", str(bdir)], env_msvc=msvc_env)
    warns = warnings_in(out)
    if warns:
        raise RuntimeError("compiler warnings:\n" + "\n".join(warns[:20]))
    if test:
        out = run(["ctest", "--test-dir", str(bdir), "--output-on-failure"], env_msvc=msvc_env,
                  extra_env={"UBSAN_OPTIONS": "halt_on_error=1:print_stacktrace=1"})
        summary = [l for l in out.splitlines() if "tests passed" in l]
        return summary[-1].strip() if summary else "tests run"
    return "built"


def find_clang() -> str | None:
    if IS_WINDOWS:
        cand = Path(r"C:\Program Files\LLVM\bin\clang++.exe")
        return str(cand).replace("\\", "/") if cand.exists() else None
    return shutil.which("clang++")


def step_host_release() -> str:
    return cmake_build_test("host-release", ["-DCMAKE_BUILD_TYPE=Release", *ALL_OPTIONS])


def step_host_asan() -> str:
    return cmake_build_test("host-asan", ["-DCMAKE_BUILD_TYPE=Debug", "-DCYKIVE_BUILD_TESTS=ON",
                                          "-DCYKIVE_SANITIZE_ADDRESS=ON"])


def step_portable_endian() -> str:
    return cmake_build_test("portable-endian", ["-DCMAKE_BUILD_TYPE=Release", "-DCYKIVE_BUILD_TESTS=ON",
                                                "-DCYKIVE_FORCE_PORTABLE_ENDIAN=ON"])


def step_clang() -> str:
    clang = find_clang()
    if not clang:
        raise Skip("clang++ not found")
    return cmake_build_test("clang", ["-DCMAKE_BUILD_TYPE=Release", *ALL_OPTIONS], compiler=clang)


def wsl_distro() -> str | None:
    if not IS_WINDOWS or not shutil.which("wsl"):
        return None
    res = subprocess.run(["wsl", "-l", "-q"], capture_output=True)
    names = [n.strip() for n in res.stdout.decode("utf-16-le", errors="ignore").splitlines() if n.strip()]
    for n in names:
        if n.lower().startswith("ubuntu"):
            return n
    return names[0] if names else None


def to_wsl_path(p: Path) -> str:
    drive = p.drive.rstrip(":").lower()
    return f"/mnt/{drive}" + p.as_posix()[2:]


def step_wsl_gcc() -> str:
    distro = wsl_distro()
    if not distro:
        raise Skip("no WSL distribution")
    src = to_wsl_path(ROOT)
    script = f"""set -e
command -v g++ >/dev/null && command -v cmake >/dev/null && command -v ninja >/dev/null || {{ echo NO_TOOLCHAIN; exit 3; }}
codecs=""
[ -f /usr/include/lz4.h ] && codecs="$codecs -DCYKIVE_WITH_LZ4=ON"
[ -f /usr/include/zstd.h ] && codecs="$codecs -DCYKIVE_WITH_ZSTD=ON"
B=$HOME/cykive-ci
cmake -S {src} -B $B/gcc-rel -G Ninja -DCMAKE_BUILD_TYPE=Release {' '.join(ALL_OPTIONS)} $codecs >/dev/null
cmake --build $B/gcc-rel 2>&1 | grep -E 'warning:' | sort -u > $B/warn.txt || true
ctest --test-dir $B/gcc-rel --output-on-failure | grep 'tests passed'
cmake -S {src} -B $B/gcc-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCYKIVE_BUILD_TESTS=ON -DCYKIVE_SANITIZE_ADDRESS=ON $codecs >/dev/null
cmake --build $B/gcc-asan 2>&1 | grep -E 'warning:' | sort -u >> $B/warn.txt || true
UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 ctest --test-dir $B/gcc-asan --output-on-failure | grep 'tests passed'
cat $B/warn.txt
"""
    BUILD.mkdir(exist_ok=True)
    sh = BUILD / "ci-wsl.sh"
    sh.write_bytes(script.encode("utf-8"))  # LF line endings
    res = subprocess.run(["wsl", "-d", distro, "--", "bash", "-l", to_wsl_path(sh)], capture_output=True,
                         text=True, errors="replace")
    out = (res.stdout + res.stderr).replace("\r", "")
    if res.returncode == 3 or "NO_TOOLCHAIN" in out:
        raise Skip("g++/cmake/ninja missing in WSL")
    if res.returncode != 0:
        raise RuntimeError("\n".join(out.splitlines()[-40:]))
    warns = [l for l in out.splitlines() if "warning:" in l]
    if warns:
        raise RuntimeError("GCC warnings:\n" + "\n".join(warns[:20]))
    return " | ".join(l.strip() for l in out.splitlines() if "tests passed" in l)


def step_linux_codecs() -> str:
    if IS_WINDOWS:
        raise Skip("covered by wsl-gcc on Windows")
    opts = ["-DCMAKE_BUILD_TYPE=Release", "-DCYKIVE_BUILD_TESTS=ON"]
    if Path("/usr/include/lz4.h").exists():
        opts.append("-DCYKIVE_WITH_LZ4=ON")
    if Path("/usr/include/zstd.h").exists():
        opts.append("-DCYKIVE_WITH_ZSTD=ON")
    if len(opts) == 2:
        raise Skip("liblz4/libzstd headers not installed")
    return cmake_build_test("linux-codecs", opts, msvc_env=False)


def find_ndk() -> Path | None:
    for var in ("ANDROID_NDK_HOME", "ANDROID_NDK_ROOT", "ANDROID_NDK"):
        if os.environ.get(var):
            return Path(os.environ[var])
    sdk = Path(os.environ.get("ANDROID_HOME") or os.environ.get("ANDROID_SDK_ROOT") or
               (Path(os.environ.get("LOCALAPPDATA", "")) / "Android" / "Sdk" if IS_WINDOWS
                else Path.home() / "Android" / "Sdk"))
    ndks = sorted((sdk / "ndk").glob("*/build/cmake/android.toolchain.cmake")) if (sdk / "ndk").exists() else []
    return ndks[-1].parent.parent.parent if ndks else None


def step_android() -> str:
    ndk = find_ndk()
    if ndk is None:
        raise Skip("Android NDK not found")
    toolchain = (ndk / "build" / "cmake" / "android.toolchain.cmake").as_posix()
    cmake_build_test("android", [f"-DCMAKE_TOOLCHAIN_FILE={toolchain}", "-DANDROID_ABI=arm64-v8a",
                                 "-DANDROID_PLATFORM=android-28", "-DCMAKE_BUILD_TYPE=Release", *ALL_OPTIONS],
                     test=False)
    return f"arm64-v8a built with NDK {ndk.name} (not executed)"


ANDROID_TESTS = [
    "cykive_contracts", "cykive_reflection_regression", "cykive_binary_regression",
    "cykive_versioning_regression", "cykive_json_convert_regression", "cykive_bitstream_delta_regression",
    "cykive_security_fuzz_regression", "cykive_allocation_budgets", "cykive_net_snapshot_regression",
    "cykive_property_fuzz",
]


def find_adb() -> str | None:
    adb = shutil.which("adb")
    if adb:
        return adb
    sdk = Path(os.environ.get("ANDROID_HOME") or os.environ.get("ANDROID_SDK_ROOT") or
               (Path(os.environ.get("LOCALAPPDATA", "")) / "Android" / "Sdk" if IS_WINDOWS
                else Path.home() / "Android" / "Sdk"))
    cand = sdk / "platform-tools" / ("adb.exe" if IS_WINDOWS else "adb")
    return str(cand) if cand.exists() else None


def step_android_device(serial: str) -> str:
    adb = find_adb()
    if adb is None:
        raise Skip("adb not found")
    bdir = BUILD / "ci-android"
    if not (bdir / "cykive_contracts").exists():
        raise Skip("android build missing (run the android step first)")
    devices = [l.split(chr(9))[0] for l in run([adb, "devices"]).splitlines()[1:] if l.strip().endswith("device")]
    if not devices:
        raise Skip("no adb device connected")
    dev = serial or devices[0]
    base = [adb, "-s", dev]
    remote = "/data/local/tmp/cykive-ci"
    model = run([*base, "shell", "getprop", "ro.product.model"]).strip()
    run([*base, "shell", "mkdir", "-p", remote])
    try:
        for t in ANDROID_TESTS:
            run([*base, "push", str(bdir / t), f"{remote}/{t}"])
        script = f"cd {remote} && chmod 755 cykive_* && fails=0 && for t in {' '.join(ANDROID_TESTS)}; do "                  f"./$t >/dev/null 2>&1 || {{ echo FAILED $t; fails=1; }}; done; echo DONE $fails"
        out = run([*base, "shell", script])
    finally:
        subprocess.run([*base, "shell", "rm", "-rf", remote], capture_output=True)
    if "DONE 0" not in out:
        raise RuntimeError(out.strip())
    return f"{len(ANDROID_TESTS)} test programs passed on {model} ({dev})"


def step_fuzz(iterations: int) -> str:
    exe = BUILD / "ci-host-release" / ("cykive_property_fuzz.exe" if IS_WINDOWS else "cykive_property_fuzz")
    if not exe.exists():
        raise Skip("host-release build missing")
    lines = []
    for seed in ("0x1234567", "0xC0FFEE", "0xBADF00D"):
        out = run([str(exe), str(iterations), seed])
        lines.append(out.strip().splitlines()[-1])
    return " | ".join(l.replace("[PropertyFuzz] ", "") for l in lines)


def step_libfuzzer(seconds: int) -> str:
    clang = find_clang()
    if not clang:
        raise Skip("clang++ not found")
    bdir = BUILD / "ci-libfuzzer"
    run(["cmake", "-S", str(ROOT), "-B", str(bdir), "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
         f"-DCMAKE_CXX_COMPILER={clang}", "-DCYKIVE_BUILD_LIBFUZZER=ON", "-DCYKIVE_BUILD_TESTS=ON"],
        env_msvc=IS_WINDOWS)
    run(["cmake", "--build", str(bdir), "--target", "cykive_libfuzzer", "cykive_property_fuzz"], env_msvc=IS_WINDOWS)
    corpus = bdir / "corpus"
    seeds = bdir / "seeds"
    corpus.mkdir(exist_ok=True)
    seeds.mkdir(exist_ok=True)
    suffix = ".exe" if IS_WINDOWS else ""
    run([str(bdir / f"cykive_property_fuzz{suffix}"), "--seeds", str(seeds), "64"], env_msvc=IS_WINDOWS)
    out = run([str(bdir / f"cykive_libfuzzer{suffix}"), f"-max_total_time={seconds}", "-rss_limit_mb=4096",
               f"-artifact_prefix={bdir.as_posix()}/", str(corpus), str(seeds)], env_msvc=IS_WINDOWS)
    done = [l for l in out.splitlines() if l.startswith("Done ")]
    return done[-1].strip() if done else "completed"


def step_install() -> str:
    run([sys.executable, str(ROOT / "scripts" / "validate.py"), "--build-dir", "build/ci-install",
         "--install-dir", "build/ci-install-prefix"], env_msvc=IS_WINDOWS)
    return "install + consumer OK"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--only", default="")
    parser.add_argument("--skip", default="")
    parser.add_argument("--fuzz-iterations", type=int, default=20000)
    parser.add_argument("--libfuzzer-seconds", type=int, default=120)
    parser.add_argument("--android-device", nargs="?", const="", default=None, metavar="SERIAL",
                        help="also run the Android tests on an adb device (optionally a specific serial)")
    args = parser.parse_args()

    steps = [
        ("host-release", step_host_release),
        ("host-asan", step_host_asan),
        ("portable-endian", step_portable_endian),
        ("clang", step_clang),
        ("wsl-gcc", step_wsl_gcc),
        ("linux-codecs", step_linux_codecs),
        ("android", step_android),
        ("android-device", lambda: step_android_device(args.android_device or "")),
        ("fuzz", lambda: step_fuzz(args.fuzz_iterations)),
        ("libfuzzer", lambda: step_libfuzzer(args.libfuzzer_seconds)),
        ("install", step_install),
    ]
    only = {s for s in args.only.split(",") if s}
    skip = {s for s in args.skip.split(",") if s}
    results = []
    for name, fn in steps:
        if (only and name not in only) or name in skip:
            continue
        if name == "android-device" and args.android_device is None:
            continue
        t0 = time.time()
        print(f"[ci] {name} ...", flush=True)
        try:
            detail = fn()
            results.append((name, "PASS", detail))
        except Skip as e:
            results.append((name, "SKIP", str(e)))
        except Exception as e:  # noqa: BLE001 - report every failure and keep going
            results.append((name, "FAIL", str(e)))
        print(f"[ci] {name}: {results[-1][1]} ({time.time() - t0:.0f}s) {results[-1][2].splitlines()[0] if results[-1][2] else ''}",
              flush=True)

    print("\n=== CyKive CI summary ===")
    for name, status, detail in results:
        print(f"{status:4}  {name:13} {detail.splitlines()[0] if detail else ''}")
    failed = [r for r in results if r[1] == "FAIL"]
    for name, _, detail in failed:
        print(f"\n--- {name} ---\n{detail}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
