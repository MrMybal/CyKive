# CyKive 0.4.0

[Français](VERSION.fr.md)

**Stage:** development · **Distribution:** source · **C++:** C++20 · **License:** [MIT](LICENSE).

## Initial implementation

- Binary serialization, schema evolution, unknown-field retention and explicit migration chains.
- JSON/JSONC, typed and dynamic conversion, runtime reflection, bitstreams and recursive deltas.
- Optional CLI and examples, with exported CMake targets.
- English/French manual generated with **CyDoc 0.2.0**, separate from the **CyKive 0.4.0** product version.

The binary wire format is **1**, with magic bytes `CYKIVE\0\x01`. This is separate from the library version and each application's `TypeSchema<T>::kVersion`. Keep persistent type names and field IDs stable.

## 0.4.0: CySkalyr schemas, lot 1

- `<cykive/reflect/CySkalyrAdapters.h>` now holds 43 canonical schemas: lot 0 plus the 40 types of lot 1, i.e. `Vec2/3/4` with their `D` and `I` variants, `Quat`, `Rotator`, `Transform`, `DTransform`, `RigidTransform`, `DRigidTransform`, `WorldRigidTransform`, `Mat3`, `Mat4` and `Mat3x4` with their `D` twins (memory layout, never transposed), `Aabb`, `Sphere`, `Plane`, `Ray`, `Segment`, `Capsule`, `Obb` and `Triangle` with their `D` twins, `Color`, `Color8` and `Hsv`. CySkalyr types inside them are nested structs. Lot 0 bytes are unchanged.
- Each schema checks at compile time that CySkalyr still pins the stable name and that the type has exactly the described members, in order and with their types: a change in CySkalyr stops the build instead of changing the format.
- Requires CySkalyr 0.9 (`find_dependency(CySkalyr 0.9)`; any later 0.x is accepted). Validated against CySkalyr 0.9.0 and 0.10.0 (the guard compiles unchanged) with MSVC (Release; Debug + ASan against CySokl / CySkalyr built from their last commit), Clang (Windows, Linux), GCC 13 (Release, ASan + UBSan), the portable-endian build and on a Meta Quest 3.
- `docs/ConsumerHandoff.md`, section 3.7: every schema, its size, and what reading does not do (invariants are not checked; NaN comes back canonical in deterministic binary and in JSON; an f32 is written in JSON with its exact double value).
- Fix: reading JSON into a struct with an over-aligned member (`alignas(16)`, such as CySkalyr's `Vec4` / `Quat`) no longer triggers MSVC warning C4324 under `/W4 /WX`.

## 0.3.0: CySkalyr schema adapter

- Optional `CyKive::CySkalyr` target (`CYKIVE_WITH_CYSKALYR=ON`): `<cykive/reflect/CySkalyrAdapters.h>` holds the canonical `cykive::TypeSchema` specializations of CySkalyr 0.6 maths types, the only ones allowed in Cyngine. Lot 0: `CySkalyr.DVec3`, `CySkalyr.DQuat`, `CySkalyr.SectorCoord` (version 1; names from `cysokl::typeName<T>()`; field defaults from `T{}`; full precision, no unit or frame conversion). See `docs/ConsumerHandoff.md`, section 3.7.
- The installed package exports the adapter and calls `find_dependency(CySkalyr 0.6)` only when it was built with the option; a CyKive without it neither needs nor looks for CySkalyr. `scripts/install_prefixes.py` installs the adapter into `build/install`, `install-shared`, `install-linux`, `install-linux-shared` and `install-android-arm64-v8a`.
- Validated with MSVC (Release, Debug + ASan against CySokl / CySkalyr built from their last commit), Clang (Windows, Linux), GCC 13 (Release, ASan + UBSan), the portable-endian build (MSVC, GCC, Clang) and on a Meta Quest 3, with the same frozen bytes everywhere.

## 0.2.0: runtime performance and hardening

- The binary writer encodes in one pass and produces the same bytes as before. A reused `BinaryWriter` with `writeDocumentTo` does not allocate in steady state. On a 10,000-entity save, writing is about 8x faster and reading about 5x faster. Struct reads allocate only for their own containers.
- Deltas are bit-packed, with a 32-bit fingerprint header. They add batched packets (`writeDeltaHeader`/`writeDeltaBody`), opt-in quantization from `.range()` and `DeltaValueCodec<T>`. Integers are sent relative to the baseline; strings and byte buffers as prefix/suffix edits; sequences, maps, optionals, variants and non-polymorphic pointers as nested per-element deltas. A mismatching baseline gives `DeltaIncompatible`. **The delta format changed**: deltas from earlier builds cannot be applied. The `.cykive` file format is unchanged.
- Typed JSON is streamed: writing no longer builds a `JsonValue` tree (about 16x faster, no allocation per entity) and reading decodes straight into the target (about 9x faster). Output and accept/reject behavior are byte-for-byte identical to the tree-based path. `DynamicDocument` nodes come from a pool (7 instead of 34 allocations per entity).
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
- Optional `CyKive::Lz4` (codec ID `LZ42`, with its own XXH64 of the content) and `CyKive::Zstd` (`ZST2`, frame checksum required, streaming decompression) targets: `CYKIVE_WITH_LZ4`, `CYKIVE_WITH_ZSTD`.
- `cykive::net::SnapshotHistory` for acknowledged-baseline netcode: entities keep a stable ID, so spawns and despawns do not force a full snapshot. Ticks may wrap (serial-number arithmetic), and steady-state decoding does not allocate.
- Tooling: a property fuzzer in CTest, a libFuzzer target (`CYKIVE_BUILD_LIBFUZZER`), a game benchmark (`CYKIVE_BUILD_BENCHMARKS`), an allocation-budget test and `scripts/ci.py`. That script runs the local matrix: MSVC, ASan, Clang, a portable-endian build (`CYKIVE_FORCE_PORTABLE_ENDIAN`, which runs the big-endian byte-wise paths), GCC in WSL, the Android NDK build, fuzzing and the install check.

## Limitations

- This source tree does not supply prebuilt platform packages. Build presets and the Android helper do not establish universal target compatibility.
- Compression uses `ICompressionCodec`. The optional LZ4/Zstd adapters need the libraries, which are not bundled. They were validated on Linux (GCC) and Windows (MSVC, Clang).
- Android arm64 was validated on a Meta Quest 3 (Android 14, NEON). Big-endian byte order is covered by the portable-endian build only; no big-endian CPU or emulator was run.
- Typed JSON emits non-finite floats as `null`. Use dynamic wire conversion when preserving binary type information matters; arbitrary JSON is not necessarily a CyKive document.
- Deltas require a compatible type, schema and baseline; they do not replace schema migrations.
- Read limits apply to decoding. The CLI loads its input file into memory before decoding.
- XXH64 detects accidental changes; it does not authenticate documents.

Confirmed bugs are tracked in [GitHub issues](https://github.com/MrMybal/CyKive/issues); this file does not provide a bug-by-bug inventory.
