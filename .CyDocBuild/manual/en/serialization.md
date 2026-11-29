---
id: serialization
title: Binary and JSON documents
description: Choose a representation, configure decoding and retain wire information.
section: Manual
parent: overview
order: 20
revision: 4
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

`ReadLimits::requireChecksum` rejects documents written without a checksum. A document whose `HasChecksum` flag is cleared must have a zero checksum field. Clearing that single header bit therefore cannot disable verification. `WriteOptions::maxDepth` (64) limits nesting while writing, so a very deep or cyclic `shared_ptr` graph returns `DepthLimitExceeded` instead of overflowing the stack.

To save every frame without allocating, keep one `BinaryWriter` and one output vector. `writeDocumentTo` reuses both, and once their buffers have grown it no longer allocates:

```cpp
cykive::BinaryWriter writer(write);
std::vector<uint8_t> frame;
auto st = writer.writeDocumentTo(frame, value); // same bytes as writeDocument(value, write)
```

## Zero-copy fields and background saves {#runtime}

A `std::string_view` field, or a `std::span<const uint8_t>` field (written as a U8 BulkPodArray), is read without copying: it points into the buffer passed to `readDocument`. Keep that buffer alive and unchanged while the object is in use. A compressed document is decoded into a temporary buffer, so these fields return `InvalidArgument` there. These view types are for binary documents only; use `std::string` or `std::vector` for JSON, reflection and deltas.

`CYKIVE_FORCE_PORTABLE_ENDIAN=ON` is a test-only CMake option: it disables the little-endian memcpy fast paths so that the byte-wise code used on big-endian CPUs runs and is tested on an ordinary machine (`scripts/ci.py` runs it as the `portable-endian` step).

Each `BinaryWriter` and `BinaryReader` is independent, and type registration is thread-safe. To save without stalling a frame, copy the state on the game thread, then encode and write it on a worker thread that keeps its own writer. For a large world, write one document per region or chunk instead of one monolithic file: each chunk can then be saved, streamed or reloaded on its own.

## JSON and dynamic documents at runtime {#json-runtime}

`JsonWriter::writeToString<T>` writes typed values straight into the output text, without building a `JsonValue` tree. The text is byte-identical to `JsonWriter::formatJson` applied to `writeStruct(value)`, for every `JsonWriteOptions` combination. To save repeatedly without allocating, keep one `std::string` and use the `Status writeToString(value, out, options)` overload. Once the string has grown, writing allocates nothing.

`JsonReader::readFromString<T>` validates the whole text without allocating, then decodes it straight into the target. Numbers, booleans and object keys need no allocation; strings are copied into the target's `std::string`. Validation applies the rules and limits of `JsonReader::parseJson`, so the same documents are accepted or rejected, with the same error codes. A document with duplicate object keys, where the last value wins, goes through a `JsonValue` tree, and so does a rejected document, to report the error. Text that is not valid JSON leaves the target unchanged. A JSON migration, or a polymorphic codec registered with `setPolymorphicJsonCodec`, receives a tree of the object it reads. The other allocations belong to the target: strings longer than the small-string buffer, vectors, maps and owned pointers.

`DynamicDocument::readFromBytes` allocates its nodes, and their `shared_ptr` control blocks, from blocks owned by the document. Field vectors, byte payloads, and names longer than the small-string buffer remain separate allocations. A node kept after its document is destroyed stays valid, but it also keeps the memory of all the document's nodes until it is released.

## JSONC and compression {#extensions}

Set `JsonReadOptions::allowComments` and `allowTrailingCommas` explicitly to accept JSONC. Both default to `false`. `.alias("oldName")` on a schema field accepts a previous JSON name.

Supply an `ICompressionCodec` through writing and reading options to use compression. The core libraries include only the dependency-free `RleCompressionCodec`; the LZ4 and Zstd codecs below are optional. The reader needs the corresponding codec, with a matching codec ID. A checksum detects accidental corruption, not malicious modification; authenticate data separately when your application needs that guarantee.

## Optional LZ4 and Zstd codecs {#codecs}

Configure CyKive with `-DCYKIVE_WITH_LZ4=ON` or `-DCYKIVE_WITH_ZSTD=ON`; both default to `OFF`. CMake looks for the library's own package first (`find_package(lz4 CONFIG)` or `find_package(zstd CONFIG)`), then for its header and library. Set `LZ4_ROOT`, `ZSTD_ROOT` or `CMAKE_PREFIX_PATH` when they are installed elsewhere. `ZSTD_ROOT` may also point to the extracted official Windows archive, whose libraries are in `dll/` and `static/`; with the DLL, copy `libzstd.dll` next to your executable. Link `CyKive::Lz4` or `CyKive::Zstd`: these targets add the library and define `CYKIVE_HAS_LZ4=1` or `CYKIVE_HAS_ZSTD=1`. The other CyKive targets never depend on them, and the installed package looks for the libraries again only when they were enabled.

```cpp
#include "cykive/compression/ZstdCodec.h"

cykive::ZstdCompressionCodec zstd(19);       // level, clamped to the library's range
cykive::WriteOptions write;
write.compression = &zstd;
auto bytes = cykive::BinaryWriter::writeDocument(save, write);

cykive::ReadOptions read;
read.compression = &zstd;                    // any level reads any level
auto restored = cykive::BinaryReader::readDocument<SaveGame>(bytes.value(), read);
```

| Codec | Header | Codec ID | Level argument |
| --- | --- | --- | --- |
| `Lz4CompressionCodec` | `cykive/compression/Lz4Codec.h` | `"LZ42"` (`0x4C5A3432`) | `0` default, `1`–`12` LZ4 HC, negative values select fast mode with that acceleration |
| `ZstdCompressionCodec` | `cykive/compression/ZstdCodec.h` | `"ZST2"` (`0x5A535432`) | Zstd level, `3` by default |

Both codecs verify the integrity of the content themselves, even when `ReadLimits::verifyChecksum` is `false`. The LZ4 payload starts with the XXH64 of the uncompressed bytes (8 bytes, little-endian), followed by a raw block without an LZ4 frame; the input is limited to about 2 GiB. A corrupted LZ4 block can still decode to the right size, so the codec recomputes the hash after decompression. Zstd writes a single frame that records its content size and a content checksum, and the reader rejects a frame without that checksum.

Before allocating, decompression compares the declared size with `ReadLimits::maxTotalAllocationBytes`. LZ4 also rejects a size larger than 255 times its block, which is impossible for a valid block. Zstd requires the frame's content size to match the declared size, and rejects bytes after the frame. It then decodes in streaming mode into an output that grows geometrically up to the declared size, so a frame that fails early only costs the bytes it produced. In both cases a library error, a hash or checksum mismatch, or a decoded size that differs from the declaration returns `CompressionError`.
