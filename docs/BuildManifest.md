# Build manifest

What a project that compiles CyKive's sources with its own build system (Cyngine does) must know.
`CMakeLists.txt` and `cmake/SimdTargets.cmake` are the reference; this file says the same thing in
words and must be kept in step with them.

## Sources

C++20. Include directory: `include/`. No file is C, no file is generated.

### Compiled with the options of the module

```text
src/core/Cpu.cpp                      CPU detection, choice of the SIMD backend
src/reflect/TypeRegistry.cpp          run-time type registry
src/versioning/MigrationRegistry.cpp  migrations between schema versions
src/versioning/SchemaTable.cpp        schema tables written into documents
src/versioning/DynamicDocument.cpp    schema-less document view
src/json/JsonWriter.cpp               JSON (CyKive::Json)
src/json/JsonReader.cpp
src/json/Convert.cpp                  binary <-> JSON conversion
src/bitstream/BitWriter.cpp           bit streams (CyKive::BitStream)
src/bitstream/BitReader.cpp
src/simd/SimdScalar.cpp               portable kernels, on every platform
```

`/bigobj` is needed under Windows (the templates of the JSON and binary readers are large).

### SIMD files: each with options of its own

| File | x86-64, `clang-cl` (and MSVC) | x86-64, `clang++` / `g++` | ARM64 |
|---|---|---|---|
| `src/simd/SimdAvx2.cpp` | `/arch:AVX2` | `-mavx2` | excluded |
| `src/simd/SimdNeon.cpp` | excluded | excluded | none |

The rest of the library is compiled for the baseline of the architecture; `Cpu.cpp` selects the
backend at run time. No FMA is used, contraction stays off everywhere (`-ffp-contract=off`).
Other architectures compile `SimdScalar.cpp` only.

## Definitions

| Definition | Where | Value |
|---|---|---|
| `CYKIVE_HAS_AVX2_TU=1` | CyKive and every user | x86-64: `SimdAvx2.cpp` is compiled. When not defined, `cykive/core/Cpu.h` deduces it from the architecture (`_M_X64`, `__x86_64__`). |
| `CYKIVE_HAS_NEON_TU=1` | CyKive and every user | ARM64: `SimdNeon.cpp` is compiled. When not defined, deduced from `_M_ARM64`, `__aarch64__`. |
| `CYKIVE_TRACE_ENABLED` | CyKive and every user | When not defined: follows `CYINSIGHTLIB_ENABLED`, else 0. Set to 1, CyKive includes `<CyInsightLib/Macros.hpp>` and must be linked with the shared CyInsightLib runtime. |
| `CYKIVE_HAS_CYSKALYR=1` | users of `cykive/reflect/CySkalyrAdapters.h` | Only with the CySkalyr schema adapter (below). |
| `CYKIVE_HAS_LZ4`, `CYKIVE_HAS_ZSTD` | never in Cyngine | Optional codecs on external libraries; the engine's compression is CyFold. |
| `CYKIVE_FORCE_PORTABLE_ENDIAN` | never in Cyngine | Test-only: exercises the big-endian code paths. |

`cykive/reflect/CySkalyrAdapters.h` is header-only: it gives a schema to the CySkalyr types under
the stable names of `cysokl::typeName<T>()`. It is the only file of CyKive that includes CySokl or
CySkalyr; the compiled sources never do. It defines `CYKIVE_CYSKALYR_HAS_VEC3A` itself (1 when
`<cyskalyr/linear/Vec3A.h>` exists, CySkalyr 0.12 or later, and the `CySkalyr.Vec3A` schema with it).

## Compiler options

Nothing beyond the module's options and the table above. Under Clang (and clang-cl) CyKive is
compiled with `-ffp-contract=off -fno-fast-math` and never `/fp:precise` next to them (Clang 23
rejects the pair). With the trace on, CyInsightLib's macros expanded by CyKive's headers use
`__COUNTER__`: under `-Wpedantic`, Clang 23 needs `-Wno-c2y-extensions` (CyKive's CMake adds it to
its own targets when the compiler knows the option; a user with `-Wpedantic` and the trace on needs it too).

## Shader programs

None.

## System libraries

None.

## Dependencies

| Library | Version | Revision validated | Needed |
|---|---|---|---|
| CySokl | the one CySkalyr asks for (0.3.1 for CySkalyr 0.12.0) | `a2a6c2db879d62883dbf362215f814ddb6dfc73e` (0.3.1) | only for the CySkalyr schema adapter |
| CySkalyr | 0.9 or later 0.x (`find_package(CySkalyr 0.9)`) | `a1414a456c77c6c38cd94f8012d2d67cb36ef8bf` (0.12.0) | only for the CySkalyr schema adapter |
| CyInsightLib | 0.1.1 | `bc844721f2c1be0d037cc506be4f7d0d921329a4` (tag `v0.1.1`) | only when `CYKIVE_TRACE_ENABLED` is 1, as one shared runtime for the whole process |

The core, JSON and bit-stream libraries depend on the C++ standard library only.

## Grouping sources (unity build)

Not verified: compile the sources file by file. The two SIMD files must never be grouped (each
needs its own options).

## Threads, allocations, process

- CyKive creates no thread.
- Nothing runs before `main` that allocates.
- Allocations kept after the work, released only at thread or process exit:
  - `DeltaCodec` keeps two `thread_local` scratch `BinaryWriter`s per thread that encodes deltas
    with blob values (`include/cykive/bitstream/DeltaCodec.h`), so that their buffers are reused;
  - the JSON reader and writer keep the canonical name of a variant alternative in a function
    `static const std::string` (`include/cykive/json/JsonReader.h`, `JsonWriter.h`).
  - `TypeRegistry::global()` is a function `static` registry (`src/reflect/TypeRegistry.cpp`),
    used by the readers and writers when `options.typeRegistry` is null; it allocates only when a
    type is registered in it. A host that wants no global state passes its own registry in the
    options.
  All are destroyed at exit; a host that counts allocations before static destruction sees them.
- No process is started, nothing is downloaded at run time (the trace option fetches CyInsightLib
  at configuration only when no package is found, and never with
  `FETCHCONTENT_FULLY_DISCONNECTED=ON`).

## Tests

| Test | Source |
|---|---|
| `cykive_contracts` | `tests/Contracts.cpp` |
| `cykive_reflection_regression` | `tests/ReflectionRegression.cpp` |
| `cykive_binary_regression` | `tests/BinaryRegression.cpp` (frozen reference bytes, `tests/GoldenWireFormat.h`) |
| `cykive_versioning_regression` | `tests/VersioningRegression.cpp` |
| `cykive_json_convert_regression` | `tests/JsonAndConvertRegression.cpp` |
| `cykive_bitstream_delta_regression` | `tests/BitStreamDeltaRegression.cpp` |
| `cykive_security_fuzz_regression` | `tests/SecurityFuzzRegression.cpp` |
| `cykive_allocation_budgets` | `tests/AllocationBudgets.cpp` |
| `cykive_property_fuzz` | `tests/fuzz/PropertyFuzz.cpp` |
| `cykive_trace_regression` | `tests/TraceRegression.cpp` (with and without the trace) |
| `cykive_net_snapshot_regression` | `tests/NetSnapshotRegression.cpp` |
| `cykive_cyskalyr_adapters` | `tests/CySkalyrAdaptersRegression.cpp` (with the CySkalyr adapter) |
| `cykive_trace_cli` | `tests/TraceCli.cmake` (CMake script, with the CLI) |
| `cykive_compression_codecs` | `tests/CompressionCodecs.cpp` (with LZ4 / Zstd only; not in Cyngine) |

`tests/TestHarness.h` is included by the suites. No suite relies on `assert`: they pass with and
without `NDEBUG`.

## Building under Cyngine's conditions

`CYKIVE_CYNGINE_STRICT=ON` applies the engine's options to every CyKive target (Clang only):
`/W4 /WX /Zi /EHsc /clang:-ffp-contract=off /clang:-fno-fast-math`, `/MD`,
`_ITERATOR_DEBUG_LEVEL=0` with clang-cl; `-Werror -g -fno-omit-frame-pointer -ffp-contract=off
-fno-fast-math -fuse-ld=lld` and a static libstdc++ in executables with Clang.
`CYKIVE_CYNGINE_TIER=Debug|Development|Test|Shipping` adds the tier's optimisation and definitions
(`CYNGINE_BUILD_<TIER>`, `CYNGINE_ASSERTS`, `NDEBUG` in Test and Shipping, ThinLTO in Shipping) and
implies the strict options.

`scripts/validate_cyngine.py` configures, builds and tests the four tiers with the engine's
toolchain file, on Windows and (with `--wsl`) on Linux, with the CySkalyr adapter, the CLI and the
examples. It compiles CySokl and CySkalyr for each tier with the same toolchain into `build/deps/`
(nothing is written into their checkouts). `--cyinsight-source <checkout>` turns the trace on in
Debug, Development and Test, as in the engine. The engine must have been prepared on the machine
(`CyngineCore/Scripts/Setup.ps1`).
