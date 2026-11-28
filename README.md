# CyKive

Standalone **C++20** serialization, eternal schema versioning, and reflection library for the **Cyngine** ecosystem (MIT License, zero mandatory external dependencies).

## Features
- **Fast Deterministic Binary (`.cykive`)**: 40-byte little-endian header, XXH64 checksum, `BulkPodArray` SIMD/memcpy fast path, `Arena` zero-heap hot path, pluggable `ICompressionCodec`.
- **Eternal 3-Layer Versioning**:
  1. Automatic schema evolution by permanent `FieldId` (defaults, O(1) unknown skip, `UnknownFieldsBag` forward-compat, automatic numeric/bulk promotions).
  2. Chained explicit migrations (`v1 -> v2 -> v3 -> vN`) with cycle & gap validation, working on both Binary and JSON.
  3. Self-describing mode (`SchemaTable` + `DynamicDocument`) for schema-less inspection and semantic diffing.
- **Pure C++20 JSON / JSONC**: deterministic sorted keys, field `.alias(...)` support, lossless `.cykive` <-> `.json` conversion.
- **BitStream & Delta-Diff**: Smallest-Three quaternions, quantized floats, ranged ints, and recursive `DeltaCodec` for Prefabs, Undo/Redo, and netcode.
- **Zero-Macro C++20 Reflection**: single `TypeSchema<T>` declaration drives serialization, migrations, and runtime `TypeRegistry` inspection.

## Quick Build & Test
```bash
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCYKIVE_BUILD_TESTS=ON -DCYKIVE_BUILD_CLI=ON -DCYKIVE_BUILD_EXAMPLES=ON
cmake --build build/release
ctest --test-dir build/release --output-on-failure
cmake --install build/release --prefix build/install
```

See [docs/ConsumerHandoff.md](docs/ConsumerHandoff.md) for `find_package(CyKive CONFIG REQUIRED)` integration.
