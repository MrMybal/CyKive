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
