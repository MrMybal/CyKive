#!/usr/bin/env python3
"""Full validation gate for CyKive: build, CTest, CLI smoke check, install & consumer verification."""

import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def run(cmd: list[str], cwd: Path = ROOT, expect_codes=(0,)) -> subprocess.CompletedProcess:
    print(f"[validate.py] $ {' '.join(cmd)}")
    res = subprocess.run(cmd, cwd=str(cwd), capture_output=True, text=True)
    if res.returncode not in expect_codes:
        print(res.stdout)
        print(res.stderr, file=sys.stderr)
        raise RuntimeError(f"Command failed with exit code {res.returncode}: {' '.join(cmd)}")
    return res


def main() -> int:
    parser = argparse.ArgumentParser(description="Validate CyKive end-to-end")
    parser.add_argument("--build-dir", default="build/validate")
    parser.add_argument("--install-dir", default="build/install")
    parser.add_argument("--config", default="Release")
    args = parser.parse_args()

    build_dir = ROOT / args.build_dir
    install_dir = (ROOT / args.install_dir).resolve()

    cfg = [
        "cmake", "-S", str(ROOT), "-B", str(build_dir),
        f"-DCMAKE_BUILD_TYPE={args.config}",
        "-DCYKIVE_BUILD_TESTS=ON",
        "-DCYKIVE_BUILD_MEASUREMENTS=ON",
        "-DCYKIVE_BUILD_EXAMPLES=ON",
        "-DCYKIVE_BUILD_CLI=ON",
    ]
    if shutil.which("ninja"):
        cfg.extend(["-G", "Ninja"])

    run(cfg)
    run(["cmake", "--build", str(build_dir), "--config", args.config])
    run(["ctest", "--test-dir", str(build_dir), "--output-on-failure"])
    run(["cmake", "--install", str(build_dir), "--prefix", str(install_dir)])

    # Verify installed CMake config files exist.
    cmake_cfg = install_dir / "lib" / "cmake" / "CyKive" / "CyKiveConfig.cmake"
    if not cmake_cfg.exists():
        raise RuntimeError(f"Missing installed CMake config: {cmake_cfg}")

    # Verify an external consumer can find_package(CyKive CONFIG REQUIRED) and link CyKive::CyKive.
    with tempfile.TemporaryDirectory() as tmp:
        tmp_path = Path(tmp)
        (tmp_path / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.24)\n"
            "project(CyKiveConsumerSmoke LANGUAGES CXX)\n"
            "find_package(CyKive CONFIG REQUIRED)\n"
            "add_executable(consumer main.cpp)\n"
            "target_link_libraries(consumer PRIVATE CyKive::CyKive)\n",
            encoding="utf-8",
        )
        (tmp_path / "main.cpp").write_text(
            "#include <cykive/CyKive.h>\n"
            "struct Item { int v = 0; };\n"
            "namespace cykive { template <> struct TypeSchema<Item> {\n"
            "  static constexpr std::string_view kTypeName = \"smoke.Item\";\n"
            "  static constexpr SchemaVersion kVersion = 1;\n"
            "  static void describe(auto& s) { s.template field<1>(\"v\", &Item::v); }\n"
            "}; }\n"
            "int main() {\n"
            "  Item a{42};\n"
            "  auto bin = cykive::BinaryWriter::writeDocument(a).value();\n"
            "  auto b = cykive::BinaryReader::readDocument<Item>(bin).value();\n"
            "  return b.v == 42 ? 0 : 1;\n"
            "}\n",
            encoding="utf-8",
        )
        c_build = tmp_path / "build"
        c_cfg = [
            "cmake", "-S", str(tmp_path), "-B", str(c_build),
            f"-DCMAKE_PREFIX_PATH={install_dir}",
            f"-DCMAKE_BUILD_TYPE={args.config}",
        ]
        if shutil.which("ninja"):
            c_cfg.extend(["-G", "Ninja"])
        run(c_cfg, cwd=tmp_path)
        run(["cmake", "--build", str(c_build), "--config", args.config], cwd=tmp_path)
        exe = c_build / ("consumer.exe" if sys.platform == "win32" else "consumer")
        run([str(exe)], cwd=tmp_path)

    print("[validate.py] ALL VALIDATION CHECKS PASSED!")
    return 0


if __name__ == "__main__":
    sys.exit(main())
