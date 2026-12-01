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
  cyskalyr       CYKIVE_WITH_CYSKALYR=ON, Release, against the installed sibling packages
                 (../CySkalyr/build/install[-linux], ../CySokl/build/install[-linux])
  cyskalyr-asan  CYKIVE_WITH_CYSKALYR=ON, Debug + ASan; on Windows CySokl and CySkalyr are
                 built from the sibling sources into build/deps/ (their installs are Release only)
  cyskalyr-portable  CYKIVE_WITH_CYSKALYR=ON with CYKIVE_FORCE_PORTABLE_ENDIAN
  cyskalyr-clang CYKIVE_WITH_CYSKALYR=ON with Clang (Windows: against the MSVC Release packages)
  cyskalyr-install  install with the adapter, then build (warnings as errors) and run the consumer
                 tests/consumer/CySkalyrAdapter against the installed package
  (wsl-gcc also runs Clang, and with the Linux sibling packages the adapter under GCC Release,
   ASan+UBSan and portable endian and Clang Release and portable endian; android builds it too)

Usage: python scripts/ci.py [--only a,b] [--skip a,b] [--fuzz-iterations N] [--libfuzzer-seconds S]
Build trees go to build/ci-<name>. Exit code is non-zero if any executed step failed.
"""

from __future__ import annotations

import argparse
import os
import platform
import re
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
SK={to_wsl_path(CYNGINE / "CySkalyr" / "build" / "install-linux")}
SO={to_wsl_path(CYNGINE / "CySokl" / "build" / "install-linux")}
if [ -d "$SK/lib/cmake" ] && [ -d "$SO/lib/cmake" ]; then
  cmake -S {src} -B $B/gcc-sk-rel -G Ninja -DCMAKE_BUILD_TYPE=Release -DCYKIVE_BUILD_TESTS=ON -DCYKIVE_WITH_CYSKALYR=ON "-DCMAKE_PREFIX_PATH=$SK;$SO" >/dev/null
  cmake --build $B/gcc-sk-rel 2>&1 | grep -E 'warning:' | sort -u >> $B/warn.txt || true
  test -x $B/gcc-sk-rel/cykive_cyskalyr_adapters
  ctest --test-dir $B/gcc-sk-rel --output-on-failure | grep 'tests passed' | sed 's/$/ [CySkalyr adapter]/'
  cmake -S {src} -B $B/gcc-sk-asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCYKIVE_BUILD_TESTS=ON -DCYKIVE_SANITIZE_ADDRESS=ON -DCYKIVE_WITH_CYSKALYR=ON "-DCMAKE_PREFIX_PATH=$SK;$SO" >/dev/null
  cmake --build $B/gcc-sk-asan 2>&1 | grep -E 'warning:' | sort -u >> $B/warn.txt || true
  test -x $B/gcc-sk-asan/cykive_cyskalyr_adapters
  UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 ctest --test-dir $B/gcc-sk-asan --output-on-failure | grep 'tests passed' | sed 's/$/ [CySkalyr adapter, ASan+UBSan]/'
  cmake -S {src} -B $B/gcc-sk-portable -G Ninja -DCMAKE_BUILD_TYPE=Release -DCYKIVE_BUILD_TESTS=ON -DCYKIVE_FORCE_PORTABLE_ENDIAN=ON -DCYKIVE_WITH_CYSKALYR=ON "-DCMAKE_PREFIX_PATH=$SK;$SO" >/dev/null
  cmake --build $B/gcc-sk-portable 2>&1 | grep -E 'warning:' | sort -u >> $B/warn.txt || true
  test -x $B/gcc-sk-portable/cykive_cyskalyr_adapters
  ctest --test-dir $B/gcc-sk-portable --output-on-failure | grep 'tests passed' | sed 's/$/ [CySkalyr adapter, portable endian]/'
fi
CLANG=$(command -v clang++-18 || command -v clang++ || true)
if [ -n "$CLANG" ]; then
  cmake -S {src} -B $B/clang-rel -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=$CLANG {' '.join(ALL_OPTIONS)} >/dev/null
  cmake --build $B/clang-rel 2>&1 | grep -E 'warning:' | sort -u >> $B/warn.txt || true
  ctest --test-dir $B/clang-rel --output-on-failure | grep 'tests passed' | sed 's/$/ [Clang]/'
  if [ -d "$SK/lib/cmake" ] && [ -d "$SO/lib/cmake" ]; then
    for mode in rel portable; do
      extra=""; [ $mode = portable ] && extra="-DCYKIVE_FORCE_PORTABLE_ENDIAN=ON"
      cmake -S {src} -B $B/clang-sk-$mode -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=$CLANG -DCYKIVE_BUILD_TESTS=ON $extra -DCYKIVE_WITH_CYSKALYR=ON "-DCMAKE_PREFIX_PATH=$SK;$SO" >/dev/null
      cmake --build $B/clang-sk-$mode 2>&1 | grep -E 'warning:' | sort -u >> $B/warn.txt || true
      test -x $B/clang-sk-$mode/cykive_cyskalyr_adapters
      ctest --test-dir $B/clang-sk-$mode --output-on-failure | grep 'tests passed' | sed "s/$/ [Clang, CySkalyr adapter, $mode]/"
    done
  fi
fi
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
    adapter: list[str] = []
    sk = sibling_prefix("CySkalyr", "install-android-arm64-v8a")
    so = sibling_prefix("CySokl", "install-android-arm64-v8a")
    if sk is not None and so is not None:
        # The NDK toolchain restricts package searches to its sysroot: point at the configs.
        adapter = ["-DCYKIVE_WITH_CYSKALYR=ON", f"-DCySkalyr_DIR={(sk / 'lib' / 'cmake' / 'CySkalyr').as_posix()}",
                   f"-DCySokl_DIR={(so / 'lib' / 'cmake' / 'CySokl').as_posix()}"]
    cmake_build_test("android", [f"-DCMAKE_TOOLCHAIN_FILE={toolchain}", "-DANDROID_ABI=arm64-v8a",
                                 "-DANDROID_PLATFORM=android-28", "-DCMAKE_BUILD_TYPE=Release", *ALL_OPTIONS, *adapter],
                     test=False)
    extra = " + CySkalyr adapter" if adapter else ""
    return f"arm64-v8a built with NDK {ndk.name}{extra} (not executed)"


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
    tests = list(ANDROID_TESTS)
    if (bdir / "cykive_cyskalyr_adapters").exists():
        tests.append("cykive_cyskalyr_adapters")
    try:
        for t in tests:
            run([*base, "push", str(bdir / t), f"{remote}/{t}"])
        script = f"cd {remote} && chmod 755 cykive_* && fails=0 && for t in {' '.join(tests)}; do "                  f"./$t >/dev/null 2>&1 || {{ echo FAILED $t; fails=1; }}; done; echo DONE $fails"
        out = run([*base, "shell", script])
    finally:
        subprocess.run([*base, "shell", "rm", "-rf", remote], capture_output=True)
    if "DONE 0" not in out:
        raise RuntimeError(out.strip())
    return f"{len(tests)} test programs passed on {model} ({dev})"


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


# ---- CySkalyr schema adapter (CYKIVE_WITH_CYSKALYR) ------------------------------------------
CYNGINE = ROOT.parent
HOST_PREFIX = "install" if IS_WINDOWS else "install-linux"


def project_version() -> str:
    """The VERSION of project(CyKive ...) in the root CMakeLists.txt."""
    m = re.search(r"project\(\s*CyKive\s.*?VERSION\s+([0-9.]+)", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"),
                  re.S)
    if not m:
        raise RuntimeError("project version not found in CMakeLists.txt")
    return m.group(1)


def sibling_prefix(repo: str, name: str) -> Path | None:
    prefix = CYNGINE / repo / "build" / name
    return prefix if (prefix / "lib" / "cmake").exists() else None


def cyskalyr_prefix_options(name: str = HOST_PREFIX) -> list[str]:
    sk = sibling_prefix("CySkalyr", name)
    so = sibling_prefix("CySokl", name)
    if sk is None or so is None:
        raise Skip(f"sibling CySkalyr/CySokl packages build/{name} not found")
    return ["-DCYKIVE_WITH_CYSKALYR=ON", f"-DCMAKE_PREFIX_PATH={sk.as_posix()};{so.as_posix()}"]


def git_head(repo: Path) -> str:
    res = subprocess.run(["git", "-C", str(repo), "rev-parse", "HEAD"], capture_output=True, text=True)
    if res.returncode != 0:
        raise Skip(f"{repo} is not a git checkout")
    return res.stdout.strip()


def export_head(repo: Path, dest: Path) -> None:
    """Copies the files of the last commit of `repo` (git archive: read-only for the repository,
    ignores its working tree) into `dest`."""
    if dest.exists():
        shutil.rmtree(dest)
    dest.mkdir(parents=True)
    archive = dest.parent / f"{dest.name}.tar"
    with open(archive, "wb") as out:
        res = subprocess.run(["git", "-C", str(repo), "archive", "--format=tar", "HEAD"], stdout=out)
    if res.returncode != 0:
        raise RuntimeError(f"git archive failed for {repo}")
    import tarfile
    with tarfile.open(archive) as tar:
        tar.extractall(dest, filter="data")
    archive.unlink()


def build_cyskalyr_deps(variant: str, build_type: str, asan: bool, compiler: str | None = None) -> Path:
    """Builds CySokl, then CySkalyr, from the LAST COMMIT of the sibling checkouts (not their working
    trees) into build/deps/<variant>/ and returns the install prefix. Nothing is written inside the
    CySokl / CySkalyr checkouts."""
    repos = {repo: CYNGINE / repo for repo in ("CySokl", "CySkalyr")}
    for repo, src in repos.items():
        if not (src / "CMakeLists.txt").exists():
            raise Skip(f"{repo} sources not found at {src}")
    base = BUILD / "deps" / variant
    prefix = base / "install"
    fingerprint = f"{build_type} asan={asan} compiler={compiler} " + " ".join(
        f"{repo}@{git_head(src)}" for repo, src in repos.items())
    stamp = base / "stamp.txt"
    if stamp.exists() and stamp.read_text(encoding="utf-8") == fingerprint and (prefix / "lib" / "cmake").exists():
        return prefix
    if prefix.exists():
        shutil.rmtree(prefix)  # private to this build tree, never an official prefix
    for repo, repo_dir in repos.items():
        tag = repo.upper()
        src = base / f"{repo.lower()}-src"
        export_head(repo_dir, src)
        bdir = base / f"{repo.lower()}-build"
        if bdir.exists():
            shutil.rmtree(bdir)
        cfg = ["cmake", "-S", str(src), "-B", str(bdir), "-G", "Ninja", f"-DCMAKE_BUILD_TYPE={build_type}",
               f"-DCMAKE_PREFIX_PATH={prefix.as_posix()}", f"-D{tag}_BUILD_TESTS=OFF", f"-D{tag}_BUILD_EXAMPLES=OFF",
               f"-D{tag}_BUILD_MEASUREMENTS=OFF", f"-D{tag}_INSTALL=ON", f"-D{tag}_SANITIZE_ADDRESS={'ON' if asan else 'OFF'}"]
        if compiler:
            cfg.append(f"-DCMAKE_CXX_COMPILER={compiler}")
        run(cfg, env_msvc=IS_WINDOWS)
        run(["cmake", "--build", str(bdir)], env_msvc=IS_WINDOWS)
        run(["cmake", "--install", str(bdir), "--prefix", str(prefix)], env_msvc=IS_WINDOWS)
    stamp.write_text(fingerprint, encoding="utf-8")
    return prefix


def require_adapter_test(summary: str, bdir: Path) -> str:
    exe = bdir / ("cykive_cyskalyr_adapters.exe" if IS_WINDOWS else "cykive_cyskalyr_adapters")
    if not exe.exists():
        raise RuntimeError("the CySkalyr adapter test was not built")
    return summary + " (incl. cykive_cyskalyr_adapters)"


def step_cyskalyr() -> str:
    opts = cyskalyr_prefix_options()
    return require_adapter_test(cmake_build_test("cyskalyr", ["-DCMAKE_BUILD_TYPE=Release", *ALL_OPTIONS, *opts]),
                                BUILD / "ci-cyskalyr")


def step_cyskalyr_asan() -> str:
    if IS_WINDOWS:
        # MSVC: a Debug + ASan executable cannot link the Release packages (CRT, annotations).
        prefix = build_cyskalyr_deps("msvc-debug-asan", "Debug", True)
        opts = ["-DCYKIVE_WITH_CYSKALYR=ON", f"-DCMAKE_PREFIX_PATH={prefix.as_posix()}"]
    else:
        opts = cyskalyr_prefix_options()
    summary = cmake_build_test("cyskalyr-asan", ["-DCMAKE_BUILD_TYPE=Debug", "-DCYKIVE_BUILD_TESTS=ON",
                                                 "-DCYKIVE_SANITIZE_ADDRESS=ON", *opts])
    return require_adapter_test(summary, BUILD / "ci-cyskalyr-asan")


def step_cyskalyr_portable() -> str:
    opts = cyskalyr_prefix_options()
    summary = cmake_build_test("cyskalyr-portable", ["-DCMAKE_BUILD_TYPE=Release", "-DCYKIVE_BUILD_TESTS=ON",
                                                     "-DCYKIVE_FORCE_PORTABLE_ENDIAN=ON", *opts])
    return require_adapter_test(summary, BUILD / "ci-cyskalyr-portable")


def step_cyskalyr_clang() -> str:
    clang = find_clang()
    if not clang:
        raise Skip("clang++ not found")
    opts = cyskalyr_prefix_options()
    summary = cmake_build_test("cyskalyr-clang", ["-DCMAKE_BUILD_TYPE=Release", "-DCYKIVE_BUILD_TESTS=ON", *opts],
                               compiler=clang)
    return require_adapter_test(summary, BUILD / "ci-cyskalyr-clang")


def step_cyskalyr_install() -> str:
    """Installs CyKive with the adapter into a scratch prefix and builds + runs the consumer."""
    opts = cyskalyr_prefix_options()
    prefix_path = opts[1].split("=", 1)[1]
    bdir = BUILD / "ci-cyskalyr-install"
    prefix = BUILD / "ci-cyskalyr-install-prefix"
    if prefix.exists():
        shutil.rmtree(prefix)
    run(["cmake", "-S", str(ROOT), "-B", str(bdir), "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", *opts],
        env_msvc=IS_WINDOWS)
    run(["cmake", "--build", str(bdir)], env_msvc=IS_WINDOWS)
    run(["cmake", "--install", str(bdir), "--prefix", str(prefix)], env_msvc=IS_WINDOWS)
    cdir = BUILD / "ci-cyskalyr-consumer"
    run(["cmake", "-S", str(ROOT / "tests" / "consumer" / "CySkalyrAdapter"), "-B", str(cdir), "-G", "Ninja",
         "-DCMAKE_BUILD_TYPE=Release", f"-DCMAKE_PREFIX_PATH={prefix.as_posix()};{prefix_path}",
         f"-DCYKIVE_EXPECTED_VERSION={project_version()}"], env_msvc=IS_WINDOWS)
    run(["cmake", "--build", str(cdir)], env_msvc=IS_WINDOWS)
    out = run([str(cdir / ("cykive_cyskalyr_consumer.exe" if IS_WINDOWS else "cykive_cyskalyr_consumer"))])
    if "cykive_cyskalyr_consumer: OK" not in out:
        raise RuntimeError(out)
    return f"installed package {project_version()}: find_dependency(CySkalyr) + consumer (warnings as errors) OK"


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
        ("cyskalyr", step_cyskalyr),
        ("cyskalyr-asan", step_cyskalyr_asan),
        ("cyskalyr-portable", step_cyskalyr_portable),
        ("cyskalyr-clang", step_cyskalyr_clang),
        ("cyskalyr-install", step_cyskalyr_install),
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
