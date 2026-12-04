# Validation & Security Verification

## Automated Suites (`CTest`)
1. `cykive_contracts`: official XXH64 test vectors, streaming parity, endianness, canonical NaN, `Arena`, `ReadLimits`, SIMD/scalar parity.
2. `cykive_reflection_regression`: `TypeRegistry` dynamic introspection, aliases, ranges, STL containers, polymorphic hierarchies.
3. `cykive_binary_regression`: full round-trip, bit-exact determinism, zero-alloc `Arena` `BulkPodArray`, auto-evolution, `UnknownFieldsBag`, pluggable compression.
4. `cykive_versioning_regression`: frozen hexadecimal binary fixtures (`kFixtureTransformV1`, `V2`, `V3`) migrated to `V4`, nested independent versioning, cycle/gap validation, forward-compat round-trip, `SchemaTable` + `DynamicDocument` diff.
5. `cykive_json_convert_regression`: deterministic sorted JSON, JSONC comments/trailing commas, field aliases, lossless Binary <-> JSON round-trip (typed & dynamic), JSON v1 -> v4 migration.
6. `cykive_bitstream_delta_regression`: bit-exact packing, quantization, Smallest-Three quaternion accuracy, chained deltas, `CyECS` Prefab + override inheritance.
7. `cykive_security_fuzz_regression`: truncation at every byte offset (binary, compressed, delta, JSON), OOM bombs (BulkPod, Sequence, String, RLE), nesting depth bombs, allocation budget caps, and 1,350+ deterministic mutation fuzz iterations.

## Running Validation
```bash
python scripts/verify_simd.py
python scripts/validate.py
```

## Under Cyngine's conditions
```bash
python scripts/validate_cyngine.py                       # Debug, Development, Test, Shipping on this host
python scripts/validate_cyngine.py --wsl                 # (Windows) also on Linux, in WSL
python scripts/validate_cyngine.py --cyinsight-source <CyInsightLib checkout>   # trace on, as in the engine
```
The engine's pinned Clang 23.1.7, CMake 4.5.1 and Ninja 1.13.2, its toolchain file, its options
(`CYKIVE_CYNGINE_STRICT`: `/W4 /WX`, no floating-point contraction, `/MD`) and its four tiers
(`CYKIVE_CYNGINE_TIER`), with CySokl and CySkalyr compiled for each tier. See
`docs/BuildManifest.md`. The reference bytes are never re-recorded: a suite that compares bytes
must pass as it is.
