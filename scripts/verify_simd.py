#!/usr/bin/env python3
"""Verify CyKive SIMD build hygiene: no global -march=native, no -ffast-math / /fp:fast."""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

FORBIDDEN_PATTERNS = [
    (re.compile(r"(^|\s)-march=native(\s|$)"), "Global -march=native is forbidden"),
    (re.compile(r"(^|\s)-ffast-math(\s|$)"), "-ffast-math is forbidden"),
    (re.compile(r"(^|\s)/fp:fast(\s|$)", re.IGNORECASE), "/fp:fast is forbidden"),
]


def main() -> int:
    files_to_check = [
        ROOT / "CMakeLists.txt",
        ROOT / "cmake" / "SimdTargets.cmake",
        ROOT / "CMakePresets.json",
    ]
    errors = []
    for path in files_to_check:
        text = path.read_text(encoding="utf-8")
        for lineno, line in enumerate(text.splitlines(), start=1):
            stripped = line.strip()
            if stripped.startswith("#"):
                continue
            for regex, msg in FORBIDDEN_PATTERNS:
                if regex.search(line):
                    errors.append(f"{path.relative_to(ROOT)}:{lineno}: {msg}")

    if errors:
        for e in errors:
            print(f"[FAIL] {e}", file=sys.stderr)
        return 1

    print("[verify_simd.py] SIMD hygiene verified: per-TU flags only, zero forbidden global flags.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
