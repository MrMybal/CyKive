---
id: api
title: Public API entry points
description: Locate the public headers, main operations and result contracts.
section: Reference
parent: overview
order: 80
revision: 1
---

## Headers and operations {#entry-points}

Use `#include <cykive/CyKive.h>` for the umbrella interface, or include the headers below individually. All names belong to namespace `cykive`. `T` denotes a supported value with a declared schema when required.

| Header under `cykive/` | Operation | Contract |
| --- | --- | --- |
| `binary/BinaryWriter.h` | `BinaryWriter::writeDocument<T>(const T&, const WriteOptions& = {})` | `Result<std::vector<uint8_t>>`; owns encoded bytes |
| `binary/BinaryReader.h` | `BinaryReader::readDocument<T>(std::span<const uint8_t>, const ReadOptions& = {})` | `Result<T>`; decodes with configured limits |
| `json/JsonWriter.h` | `JsonWriter::writeToString<T>(const T&, const JsonWriteOptions& = {})` | `Result<std::string>`; UTF-8 JSON |
| `json/JsonReader.h` | `JsonReader::readFromString<T>(std::string_view, const JsonReadOptions& = {})` | `Result<T>`; typed JSON decoding |
| `json/Convert.h` | `convertBinaryToJson<T>` / `convertJsonToBinary<T>` | Typed conversion using `TypeSchema<T>` |
| `json/Convert.h` | `convertDynamicBinaryToJson` / `convertDynamicJsonToBinary` | Conversion retaining the dynamic wire representation |
| `versioning/DynamicDocument.h` | `DynamicDocument::readFromBytes` / `writeToBytes` / `diff` | Inspect, encode and compare dynamic documents |
| `versioning/MigrationRegistry.h` | `addMigration<FromT, ToT>` / `validate` | Register application conversions and check the chain |
| `reflect/TypeRegistry.h` | `registerType<T>` / `getField` / `setField` | Metadata and checked dynamic field access |
| `bitstream/DeltaCodec.h` | `DeltaCodec::encodeDelta<T>` / `applyDeltaBytes<T>` | Encode changes and apply them to the matching baseline |

## Results and lifetimes {#results}

Test `Result<T>` or `Status` as a boolean before using a result. A failure exposes an `ErrorCode`, message and optional field path through `status()`. `Status::toString()` formats those details.

Input spans and object pointers refer to caller-owned memory during the operation. Options hold pointers to registries, codecs and arenas; keep those objects alive for the operation and for any returned view backed by arena storage. A returned byte vector or string owns its data.

This reference lists the main application entry points. The installed headers contain the complete public overloads. See [limits and options](doc:serialization#options), [migrations](doc:versioning#migrations) and [bitstreams](doc:bitstream#packing) for practical usage.
