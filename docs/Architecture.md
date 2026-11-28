# CyKive Architecture

CyKive is a standalone C++20 library (MIT license, zero mandatory external dependencies) positioned at the base of the Cyngine dependency pyramid.

## Targets
- `CyKive::Core`: Core types, deterministic XXH64, `Arena`, `ReadLimits`, C++20 reflection (`TypeSchema`, `TypeRegistry`), binary `.cykive` codec, `UnknownFieldsBag`, `MigrationRegistry`, `SchemaTable`, and `DynamicDocument`.
- `CyKive::Json`: Pure C++20 RFC 8259 / JSONC parser & deterministic sorted-key writer, field alias resolution, JSON migration chain execution, and lossless `.cykive` <-> `.json` conversion.
- `CyKive::BitStream`: Exact LSB-first `BitWriter`/`BitReader`, ranged integers, quantized floats, Smallest-Three unit quaternion packing, and recursive schema-driven `DeltaCodec`.
- `CyKive::CyKive`: Umbrella target exporting `Core` + `Json` + `BitStream`.
- `cykive_cli`: Optional CLI (`inspect`, `validate`, `to-json`, `to-bin`, `diff`).

## Determinism & Safety Invariants
- Stable 64-bit `TypeId` derived from `TypeSchema<T>::kTypeName` via `constexpr` XXH64 (never `typeid(T).name()`).
- Strict little-endian encoding, canonical NaN normalization in deterministic mode, and sorted key emission for `std::map` / `std::unordered_map`.
- Every allocation in `BinaryReader`, `JsonReader`, `BitReader`, `SchemaTable`, and `ICompressionCodec` is checked against `ReadLimits` and remaining input bytes before allocating.
