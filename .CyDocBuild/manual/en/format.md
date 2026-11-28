---
id: format
title: Binary format reference
description: Understand the version 1 header, flags and wire types.
section: Reference
parent: serialization
order: 70
revision: 1
---

## Fixed header {#header}

All fixed integers use little-endian byte order. The header is exactly 40 bytes.

| Offset | Size | Field |
| --- | --- | --- |
| 0 | 8 | Magic: `C Y K I V E 00 01` |
| 8 | 4 | Header flags |
| 12 | 4 | Root schema version |
| 16 | 8 | Root type ID |
| 24 | 8 | Payload byte size |
| 32 | 8 | XXH64 checksum of the payload when enabled |

Flags are `EmbeddedSchema=1`, `CompressedBlocks=2`, `Deterministic=4` and `HasChecksum=8`. Compression frames contain a codec ID, uncompressed size and compressed bytes. An embedded schema precedes the root struct inside the uncompressed body.

## Wire types {#wire-types}

| ID | Type | Encoding |
| --- | --- | --- |
| 0 | VarIntUnsigned | Unsigned LEB128, at most 10 bytes |
| 1 | VarIntSigned | ZigZag then LEB128 |
| 2 / 3 | Fixed32 / Fixed64 | 4 / 8 little-endian bytes |
| 4 | Bytes | VarUInt byte length, then bytes |
| 5 | Struct | Byte size, schema version, field count and fields |
| 6 | Sequence | Byte size, count, element wire type and elements |
| 7 | BulkPodArray | Numeric kind, count and contiguous little-endian data |
| 8 | Map | Byte size, count, key/value wire types and entries |
| 9 | Optional | Presence byte, then inner wire type and value when present |
| 10 | Variant | Byte size, concrete type ID, inner wire type and value |
| 11 | Null | No payload |

A struct field starts with a 16-bit field ID and an 8-bit wire type. Byte-size frames allow bounded readers and unknown-value skipping. Prefer the library's public readers over hand-written format manipulation, and check [schema identity rules](doc:versioning#identities) when implementing another producer.
