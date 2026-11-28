# Versioning & Migrations

CyKive provides 3 complementary layers of long-term compatibility:

1. **Zero-Code Auto-Evolution**:
   - Added fields receive their schema `.defaultValue(...)`.
   - Removed/unknown fields are skipped in O(1) via length-prefixed wire encoding, or preserved losslessly in `UnknownFieldsBag` (`s.unknownFields(&T::unknown)`) for forward-compatible round-trips.
   - Compatible numeric and `BulkPodArray` promotions (`float` <-> `double`, `int32` -> `int64`, `uint16` -> `uint64`, `enum` <-> integer) happen automatically on read.
2. **Explicit Chained Migrations (`MigrationRegistry`)**:
   - Register historical `v1 -> v2`, `v2 -> v3`, `v3 -> v4` transforms sharing the same `kTypeName`.
   - `MigrationRegistry::validate()` rejects cycles (`MigrationCycleDetected`) and gaps (`MigrationGapDetected`).
   - Works identically on root structs, independently versioned nested structs, and JSON files (via `attachJsonDecoder<T>()`).
3. **Self-Describing Mode (`SchemaTable` + `DynamicDocument`)**:
   - `WriteOptions::embedSchema = true` embeds field names, IDs, aliases, and wire types in the `.cykive` file so `DynamicDocument` and `cykive_cli` can inspect, convert to JSON, and semantically diff binaries without C++ headers.
