# CyKive Binary Wire Format (`.cykive` v1)

## 1. Fixed 40-Byte Little-Endian File Header
| Offset | Size | Field | Description |
| --- | --- | --- | --- |
| `0` | 8 | `magic` | `{'C','Y','K','I','V','E','\0','\x01'}` |
| `8` | 4 | `headerFlags` | Bitmask: `EmbeddedSchema (1)`, `CompressedBlocks (2)`, `Deterministic (4)`, `HasChecksum (8)` |
| `12` | 4 | `rootSchemaVersion` | `uint32_t` LE |
| `16` | 8 | `rootTypeId` | 64-bit deterministic `TypeId` LE |
| `24` | 8 | `payloadSize` | Exact byte size of payload following the 40-byte header |
| `32` | 8 | `checksumXxh64` | `XXH64(payload, seed=0)` when `HasChecksum` is set |

## 2. Payload Framing
1. If `CompressedBlocks` is set: `codecId (u32 LE) + uncompressedSize (VarUInt) + compressedBytes`.
2. In the uncompressed body, if `EmbeddedSchema` is set: `schemaTableSize (VarUInt) + SchemaTableBytes`.
3. Root `Struct` payload.

## 3. WireTypes
- `0 = VarIntUnsigned`: unsigned LEB128 (max 10 bytes).
- `1 = VarIntSigned`: ZigZag + LEB128.
- `2 = Fixed32`: 4 bytes LE (`float` with canonical NaN `0x7FC00000` in deterministic mode).
- `3 = Fixed64`: 8 bytes LE (`double` with canonical NaN `0x7FF8000000000000` in deterministic mode).
- `4 = Bytes`: `byteLen (VarUInt) + rawBytes`.
- `5 = Struct`: `byteSize (VarUInt) + schemaVersion (VarUInt) + fieldCount (VarUInt) + [FieldId(u16 LE), WireType(u8), payload]...`.
- `6 = Sequence`: `byteSize (VarUInt) + count (VarUInt) + elemWireType (u8) + elements`.
- `7 = BulkPodArray`: `BulkPodKind (u8) + count (VarUInt) + count * elemSize` contiguous LE bytes (`memcpy`/SIMD fast path).
- `8 = Map`: `byteSize (VarUInt) + count (VarUInt) + keyWireType (u8) + valWireType (u8) + sorted [key, val]...`.
- `9 = Optional`: `hasValue (u8: 0|1) + [innerWireType (u8) + payload]`.
- `10 = Variant`: `byteSize (VarUInt) + concreteTypeId (u64 LE) + [innerWireType (u8) + payload]`.
- `11 = Null`: 0 bytes.
