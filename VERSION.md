# CyKive 0.2.0

[Français](VERSION.fr.md)

**Stage:** development · **Distribution:** source · **C++:** C++20 · **License:** [MIT](LICENSE).

## Initial implementation

- Binary serialization, schema evolution, unknown-field retention and explicit migration chains.
- JSON/JSONC, typed and dynamic conversion, runtime reflection, bitstreams and recursive deltas.
- Optional CLI and examples, with exported CMake targets.
- English/French manual generated with **CyDoc 0.2.0**, separate from the **CyKive 0.2.0** product version.

The binary wire format is **1**, with magic bytes `CYKIVE\0\x01`. This is separate from the library version and each application's `TypeSchema<T>::kVersion`. Keep persistent type names and field IDs stable.

## 0.2.0: runtime performance and hardening

- The binary writer encodes in one pass and produces the same bytes as before. A reused `BinaryWriter` with `writeDocumentTo` does not allocate in steady state. On a 10,000-entity save, writing is about 8x faster and reading about 5x faster. Struct reads allocate only for their own containers.
- Deltas are bit-packed, with a 32-bit fingerprint header. They add batched packets (`writeDeltaHeader`/`writeDeltaBody`), opt-in quantization from `.range()` and `DeltaValueCodec<T>`. **The delta format changed**: deltas from earlier builds cannot be applied. The `.cykive` file format is unchanged.
- Stricter decoding rejects:
  - trailing bytes in nested blocks;
  - duplicate field IDs and map keys;
  - FieldId 0;
  - schema versions above 32 bits;
  - Null-element sequences;
  - invalid UTF-8 in JSON;
  - dynamic JSON whose child wire types contradict their container.
- Types that share a `kTypeName` (historical versions) get separate reflection entries. `setField` range-checks values. Clearing the `HasChecksum` bit no longer disables verification.
- `std::string_view` and `std::span<const uint8_t>` fields are read zero-copy from uncompressed documents.
- Optional `CyKive::Lz4` and `CyKive::Zstd` codec targets (`CYKIVE_WITH_LZ4`, `CYKIVE_WITH_ZSTD`) and the `cykive::net::SnapshotHistory` helper for acknowledged-baseline netcode.
- Tooling: a property fuzzer in CTest, a libFuzzer target (`CYKIVE_BUILD_LIBFUZZER`), a game benchmark (`CYKIVE_BUILD_BENCHMARKS`), an allocation-budget test and `scripts/ci.py`. That script runs the local matrix: MSVC, ASan, Clang, GCC in WSL, the Android NDK build, fuzzing and the install check.

## Limitations

- This source tree does not supply prebuilt platform packages. Build presets and the Android helper do not establish universal target compatibility.
- Compression uses `ICompressionCodec`. The optional LZ4/Zstd adapters need the system libraries, which are not bundled; they were validated on Linux only.
- The Android and big-endian code paths are compiled but were not executed: no device or emulator was available.
- Typed JSON emits non-finite floats as `null`. Use dynamic wire conversion when preserving binary type information matters; arbitrary JSON is not necessarily a CyKive document.
- Deltas require a compatible type, schema and baseline; they do not replace schema migrations.
- Read limits apply to decoding. The CLI loads its input file into memory before decoding.
- XXH64 detects accidental changes; it does not authenticate documents.

Confirmed bugs are tracked in [GitHub issues](https://github.com/MrMybal/CyKive/issues); this file does not provide a bug-by-bug inventory.
