---
id: serialization
title: Binary and JSON documents
description: Choose a representation, configure decoding and retain wire information.
section: Manual
parent: overview
order: 20
revision: 1
---

## Choose a representation {#formats}

| Need | Entry point | Result |
| --- | --- | --- |
| Compact typed persistence | `BinaryWriter::writeDocument<T>` | `.cykive` bytes |
| Human-editable typed data | `JsonWriter::writeToString<T>` | JSON text with type metadata by default |
| Read typed binary / JSON | `BinaryReader::readDocument<T>` / `JsonReader::readFromString<T>` | `Result<T>` |
| Inspect without C++ schemas | `DynamicDocument::readFromBytes` | A wire-level document tree |
| Preserve binary wire information in JSON | `convertDynamicBinaryToJson` | Structured dynamic JSON, not ordinary application JSON |

Typed helpers `convertBinaryToJson<T>` and `convertJsonToBinary<T>` use your schema. Typed JSON maps non-finite floating-point values to `null`, so it is not a lossless representation of every binary value. The dynamic conversion preserves the wire tree, including type and field metadata.

## Configure writing and reading {#options}

```cpp
cykive::WriteOptions write;
write.embedSchema = true;
auto bytes = cykive::BinaryWriter::writeDocument(value, write);

cykive::ReadOptions read;
read.limits.maxTotalAllocationBytes = 32ULL * 1024 * 1024;
read.limits.maxDepth = 32;
auto restored = cykive::BinaryReader::readDocument<MyType>(bytes.value(), read);
```

Check `bytes` before the read, and check `restored` before using its value. Defaults enable deterministic encoding and checksums; embedded schemas are disabled by default. Deterministic encoding sorts map entries and canonicalizes binary NaNs.

`ReadLimits` defaults to depth 64, 10,000,000 sequence elements, 64 MiB strings and a 256 MiB allocation budget. Choose smaller limits for your application. Decoding limits do not bound file loading performed by your own I/O layer.

## JSONC and compression {#extensions}

Set `JsonReadOptions::allowComments` and `allowTrailingCommas` explicitly to accept JSONC. Both default to `false`. `.alias("oldName")` on a schema field accepts a previous JSON name.

Supply an `ICompressionCodec` through writing and reading options to use compression. CyKive bundles no LZ4 or Zstd codec. The reader needs the corresponding codec, with a matching codec ID. A checksum detects accidental corruption, not malicious modification; authenticate data separately when your application needs that guarantee.
