---
id: versioning
title: Evolve a schema
description: Preserve field identities, retain unknown data and register explicit migrations.
section: Manual
parent: serialization
order: 30
revision: 1
---

## Stable identities {#identities}

`TypeSchema<T>::kTypeName` produces the stable 64-bit type ID. Keep it unchanged when renaming a C++ type. Field IDs are nonzero `uint16_t` values; never reuse an old ID for an unrelated field. Field names can change without changing binary identity; use aliases for previous JSON names.

For added fields, declare `.defaultValue(...)`. For removed fields, leave the ID retired. Compatible numeric representations can be promoted on read; use an explicit migration when meanings, structures or units change.

## Retain unknown fields {#unknown-fields}

Add `cykive::UnknownFieldsBag unknown;` to your object and call `s.unknownFields(&MyType::unknown)` in its schema. Older code can then preserve unknown binary fields when reading and writing newer documents. Without a bag, accepted unknown fields are skipped rather than retained.

## Register a chain {#migrations}

Historical schema types share one `kTypeName` and declare different `kVersion` values. After declaring both schemas:

```cpp
cykive::MigrationRegistry migrations;
auto added = migrations.addMigration<SaveV1, SaveV2>(
    [](const SaveV1& old, SaveV2& out) { out.score = old.points; });
if (!added) return 1;
migrations.attachJsonDecoder<SaveV1>();
if (!migrations.validate()) return 2;
cykive::ReadOptions options;
options.migrations = &migrations;
```

Supply the registry to `BinaryReader::readDocument<SaveV2>`. For JSON, put the same registry in `JsonReadOptions::migrations`; attach decoders for historical types used by the chain. Keep the registry alive throughout the read.

Register each conversion needed to reach the current version. Validation reports migration cycles and gaps; it cannot prove that application conversion code preserves the intended meaning. Keep representative historical data when evolving your application.

## Self-describing documents {#self-describing}

`WriteOptions::embedSchema = true` stores a `SchemaTable` for inspection through `DynamicDocument` or the [CLI](doc:cli#commands). This metadata explains the stored structure; it does not substitute for application migrations.
