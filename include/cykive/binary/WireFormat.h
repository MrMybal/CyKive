#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "cykive/core/Arena.h"
#include "cykive/core/Endian.h"
#include "cykive/core/Limits.h"
#include "cykive/core/Status.h"
#include "cykive/core/Types.h"
#include "cykive/core/Version.h"

namespace cykive {

class ICompressionCodec;
class TypeRegistry;
class MigrationRegistry;

inline constexpr std::array<uint8_t, 8> kFileMagic = {
    'C', 'Y', 'K', 'I', 'V', 'E', '\0', kWireFormatVersion
};

// Fixed 40-byte little-endian header:
// [0..7]   magic[8]
// [8..11]  headerFlags (u32 LE)
// [12..15] rootSchemaVersion (u32 LE)
// [16..23] rootTypeId (u64 LE)
// [24..31] payloadSize (u64 LE)
// [32..39] checksumXxh64 (u64 LE)
inline constexpr size_t kFileHeaderSize = 40;

struct FileHeader {
    std::array<uint8_t, 8> magic = kFileMagic;
    HeaderFlags flags = HeaderFlags::None;
    SchemaVersion rootSchemaVersion = 1;
    TypeId rootTypeId = kInvalidTypeId;
    uint64_t payloadSize = 0;
    uint64_t checksumXxh64 = 0;
};

inline void encodeFileHeader(const FileHeader& h, uint8_t out[kFileHeaderSize]) noexcept {
    for (size_t i = 0; i < 8; ++i) {
        out[i] = h.magic[i];
    }
    storeLe32(out + 8, static_cast<uint32_t>(h.flags));
    storeLe32(out + 12, h.rootSchemaVersion);
    storeLe64(out + 16, h.rootTypeId);
    storeLe64(out + 24, h.payloadSize);
    storeLe64(out + 32, h.checksumXxh64);
}

[[nodiscard]] inline Status decodeFileHeader(std::span<const uint8_t> in, FileHeader& out) {
    if (in.size() < kFileHeaderSize) {
        return Status::error(ErrorCode::UnexpectedEof, "Buffer smaller than CyKive header");
    }
    for (size_t i = 0; i < 7; ++i) {
        if (in[i] != kFileMagic[i]) {
            return Status::error(ErrorCode::InvalidMagic, "Invalid CyKive magic bytes");
        }
    }
    if (in[7] != kWireFormatVersion) {
        return Status::error(ErrorCode::UnsupportedVersion, "Unsupported CyKive wire format version");
    }
    for (size_t i = 0; i < 8; ++i) {
        out.magic[i] = in[i];
    }
    out.flags = static_cast<HeaderFlags>(loadLe32(in.data() + 8));
    out.rootSchemaVersion = loadLe32(in.data() + 12);
    out.rootTypeId = loadLe64(in.data() + 16);
    out.payloadSize = loadLe64(in.data() + 24);
    out.checksumXxh64 = loadLe64(in.data() + 32);
    return Status::ok();
}

// Encodes `value` as a LEB128 varuint into `out` (at least 10 bytes) and returns the byte count.
[[nodiscard]] inline size_t encodeVarUInt(uint8_t* out, uint64_t value) noexcept {
    size_t n = 0;
    while (value >= 0x80ULL) {
        out[n++] = static_cast<uint8_t>((value & 0x7FULL) | 0x80ULL);
        value >>= 7U;
    }
    out[n++] = static_cast<uint8_t>(value);
    return n;
}

inline void writeVarUInt(std::vector<uint8_t>& out, uint64_t value) {
    while (value >= 0x80ULL) {
        out.push_back(static_cast<uint8_t>((value & 0x7FULL) | 0x80ULL));
        value >>= 7U;
    }
    out.push_back(static_cast<uint8_t>(value));
}

inline void writeVarSInt(std::vector<uint8_t>& out, int64_t value) {
    writeVarUInt(out, zigzagEncode(value));
}

[[nodiscard]] inline Status readVarUInt(
    const uint8_t* data,
    size_t size,
    size_t& pos,
    uint64_t& out,
    const FieldPath& path = {}) {
    uint64_t result = 0;
    unsigned int shift = 0;
    for (unsigned int i = 0; i < 10; ++i) {
        if (pos >= size) {
            return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF reading VarUInt", path);
        }
        const uint8_t byte = data[pos++];
        if (i == 9 && (byte & 0xFEU) != 0) {
            return Status::error(ErrorCode::InvalidFormat, "VarUInt overflow (>64 bits)", path);
        }
        result |= static_cast<uint64_t>(byte & 0x7FU) << shift;
        if ((byte & 0x80U) == 0) {
            out = result;
            return Status::ok();
        }
        shift += 7U;
    }
    return Status::error(ErrorCode::InvalidFormat, "Unterminated VarUInt", path);
}

[[nodiscard]] inline Status readVarSInt(
    const uint8_t* data,
    size_t size,
    size_t& pos,
    int64_t& out,
    const FieldPath& path = {}) {
    uint64_t encoded = 0;
    Status st = readVarUInt(data, size, pos, encoded, path);
    if (!st) {
        return st;
    }
    out = zigzagDecode(encoded);
    return Status::ok();
}

struct WriteOptions {
    bool deterministic = true;
    bool computeChecksum = true;
    bool embedSchema = false;
    const ICompressionCodec* compression = nullptr;
    const TypeRegistry* typeRegistry = nullptr;
    // Maximum nesting depth while writing (guards against stack overflow on deep or cyclic
    // shared_ptr graphs). Matches ReadLimits::maxDepth so anything written can be read back.
    uint32_t maxDepth = 64;
};

struct ReadOptions {
    ReadLimits limits{};
    const ICompressionCodec* compression = nullptr;
    const TypeRegistry* typeRegistry = nullptr;
    const MigrationRegistry* migrations = nullptr;
    Arena* arena = nullptr;
};

} // namespace cykive
