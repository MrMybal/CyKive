#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "cykive/binary/BinaryReader.h"
#include "cykive/binary/BinaryWriter.h"
#include "cykive/bitstream/BitReader.h"
#include "cykive/bitstream/BitWriter.h"
#include "cykive/core/Endian.h"
#include "cykive/core/Limits.h"
#include "cykive/core/Status.h"
#include "cykive/core/Types.h"
#include "cykive/reflect/Schema.h"
#include "cykive/reflect/StlAdapters.h"
#include "cykive/reflect/TypeRegistry.h"

namespace cykive {

struct DeltaOptions {
    ReadLimits limits{};
    bool deterministic = true;
    const TypeRegistry* typeRegistry = nullptr;
    size_t maxPerElementMaskSize = 256;
    // Prefix each delta with a 32-bit fingerprint of (TypeId, SchemaVersion). Disable when many
    // deltas of the same type share one packet header (see writeDeltaHeader / writeDeltaBody).
    bool writeHeader = true;
    // Lossy, opt-in: encode float/double fields declared with `.range(min, max[, step])` as
    // quantized integers (step > 0 picks the resolution, otherwise quantizationBits). Values
    // outside the range (or non-finite) fall back to raw bits, so nothing is clamped.
    bool quantizeRangedFloats = false;
    uint32_t quantizationBits = 16;
};

// Customization point: specialize to give a type its own compact bit encoding inside deltas,
// e.g. smallest-three for quaternions:
//   template <> struct DeltaValueCodec<Quat> {
//       static void write(const Quat& q, BitWriter& w) { (void)w.writeUnitQuatSmallestThree(q.x, q.y, q.z, q.w); }
//       static Status read(Quat& q, BitReader& r) { return r.readUnitQuatSmallestThree(q.x, q.y, q.z, q.w); }
//   };
// The whole value is re-sent when it changed (instead of a per-field delta).
template <typename T, typename Enable = void>
struct DeltaValueCodec;

template <typename T>
concept HasDeltaValueCodec = requires(const T& c, T& m, BitWriter& w, BitReader& r) {
    DeltaValueCodec<T>::write(c, w);
    { DeltaValueCodec<T>::read(m, r) } -> std::convertible_to<Status>;
};

// Delta wire format (bit stream, LSB first):
//   [fingerprint:32]           only when DeltaOptions::writeHeader
//   [anyChanged:1]             then, when 1, the struct body:
//   struct body  := for each non-transient field in declaration order: [changed:1][payload?]
//   payload      := struct body (nested struct) | scalar bits | sequence/array mask | blob
//   scalar bits  := bool 1 bit, (u)int8/16 8/16 bits, (u)int32/64 bit-packed zigzag varint of
//                   (current - baseline), float 32 bits, double 64 bits (or quantized, opt-in)
//   vector       := [masked:1] masked ? [count:varint][per element changed bit + payload]
//                                     : aligned length-prefixed CyKive value blob
//   map / other  := aligned length-prefixed CyKive value blobs (removals + upserts for maps)
class DeltaCodec {
public:
    template <HasTypeSchema T>
    [[nodiscard]] static constexpr uint32_t fingerprint() noexcept {
        return static_cast<uint32_t>(combineTypeId(typeIdOf<T>(), TypeSchema<T>::kVersion) & 0xFFFFFFFFULL);
    }

    template <HasTypeSchema T>
    [[nodiscard]] static bool equals(const T& a, const T& b, const DeltaOptions& opts = {}) {
        return structEquals(a, b, opts);
    }

    template <HasTypeSchema T>
    static void writeDeltaHeader(BitWriter& writer) {
        writer.writeBitsFast(fingerprint<T>(), 32);
    }

    template <HasTypeSchema T>
    [[nodiscard]] static Status readDeltaHeader(BitReader& reader) {
        uint64_t fp = 0;
        if (!reader.tryReadBits(32, fp)) {
            return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF reading delta header");
        }
        if (fp != fingerprint<T>()) {
            return Status::error(ErrorCode::DeltaIncompatible, "Delta TypeId/SchemaVersion fingerprint mismatch");
        }
        return Status::ok();
    }

    // Header-less delta of one object (1 bit when nothing changed). Use with writeDeltaHeader
    // to batch many entities of the same type into one BitWriter.
    template <HasTypeSchema T>
    [[nodiscard]] static Status writeDeltaBody(
        const T& baseline,
        const T& current,
        BitWriter& writer,
        const DeltaOptions& opts = {}) {
        const size_t mark = writer.bitLength();
        writer.writeBit(true);
        Status err = Status::ok();
        const bool changed = writeStructBody(baseline, current, writer, opts, 0, err);
        if (!err) {
            writer.truncateBits(mark);
            return err;
        }
        if (!changed) {
            writer.truncateBits(mark);
            writer.writeBit(false);
        }
        return Status::ok();
    }

    template <HasTypeSchema T>
    [[nodiscard]] static Status applyDeltaBody(T& target, BitReader& reader, const DeltaOptions& opts = {}) {
        bool changed = false;
        if (!reader.tryReadBit(changed)) {
            return eof();
        }
        if (!changed) {
            return Status::ok();
        }
        Status err = Status::ok();
        applyStructBody(target, reader, opts, 0, err);
        return err;
    }

    template <HasTypeSchema T>
    [[nodiscard]] static Status writeDelta(
        const T& baseline,
        const T& current,
        BitWriter& writer,
        const DeltaOptions& opts = {}) {
        if (opts.writeHeader) {
            writeDeltaHeader<T>(writer);
        }
        return writeDeltaBody(baseline, current, writer, opts);
    }

    template <HasTypeSchema T>
    [[nodiscard]] static Status applyDelta(
        T& target,
        BitReader& reader,
        const DeltaOptions& opts = {}) {
        if (opts.writeHeader) {
            Status st = readDeltaHeader<T>(reader);
            if (!st) return st;
        }
        return applyDeltaBody(target, reader, opts);
    }

    template <HasTypeSchema T>
    [[nodiscard]] static Result<std::vector<uint8_t>> encodeDelta(
        const T& baseline,
        const T& current,
        const DeltaOptions& opts = {}) {
        BitWriter writer;
        Status st = writeDelta(baseline, current, writer, opts);
        if (!st) return st;
        return writer.takeBuffer();
    }

    // Applies a complete delta buffer; anything but zero padding after the delta is rejected.
    template <HasTypeSchema T>
    [[nodiscard]] static Status applyDeltaBytes(
        T& target,
        std::span<const uint8_t> deltaBytes,
        const DeltaOptions& opts = {}) {
        BitReader reader(deltaBytes, opts.limits);
        Status st = applyDelta(target, reader, opts);
        if (!st) return st;
        if (!reader.atPaddedEnd()) {
            return Status::error(ErrorCode::InvalidFormat, "Trailing data after delta");
        }
        return Status::ok();
    }

private:
    [[nodiscard]] static Status eof() {
        return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF in delta stream");
    }

    template <typename U>
    static constexpr bool kBitScalar = std::is_arithmetic_v<U> || std::is_enum_v<U>;

    // 32/64-bit integers are sent as the zigzag varint of (current - baseline): counters,
    // health or ammo usually move by small steps, so this is 8 bits instead of 16+.
    template <typename U>
    static constexpr bool kDeltaInt = std::is_integral_v<U> && !std::is_same_v<U, bool> && (sizeof(U) > 2);

    template <typename U>
    static void putIntDelta(BitWriter& w, U base, U cur) {
        const uint64_t diff = static_cast<uint64_t>(cur) - static_cast<uint64_t>(base); // modular
        putVarBits(w, zigzagEncode(static_cast<int64_t>(diff)));
    }

    template <typename U>
    [[nodiscard]] static bool getIntDelta(BitReader& r, U& value) {
        uint64_t enc = 0;
        if (!getVarBits(r, enc)) return false;
        const uint64_t v = static_cast<uint64_t>(value) + static_cast<uint64_t>(zigzagDecode(enc));
        if constexpr (sizeof(U) == 8) {
            value = static_cast<U>(v);
            return true;
        } else if constexpr (std::is_signed_v<U>) {
            return checkedNarrowSigned<U>(static_cast<int64_t>(v), value);
        } else {
            return checkedNarrowUnsigned<U>(v, value);
        }
    }

    // ---- equality ------------------------------------------------------------------------
    template <typename T>
    static bool valueEquals(const T& a, const T& b, const DeltaOptions& opts) {
        using U = std::remove_cvref_t<T>;
        if constexpr (std::is_same_v<U, float>) {
            return floatToLeBits(a, opts.deterministic) == floatToLeBits(b, opts.deterministic);
        } else if constexpr (std::is_same_v<U, double>) {
            return doubleToLeBits(a, opts.deterministic) == doubleToLeBits(b, opts.deterministic);
        } else if constexpr (std::is_arithmetic_v<U> || std::is_enum_v<U> ||
                             std::is_same_v<U, std::string> || kIsByteVector<U>) {
            return a == b;
        } else if constexpr (kIsStdVector<U> || kIsStdArray<U>) {
            if (a.size() != b.size()) return false;
            for (size_t i = 0; i < a.size(); ++i) {
                if (!valueEquals(a[i], b[i], opts)) return false;
            }
            return true;
        } else if constexpr (kIsStdOptional<U>) {
            if (a.has_value() != b.has_value()) return false;
            return !a.has_value() || valueEquals(*a, *b, opts);
        } else if constexpr (kIsMapLike<U>) {
            if (a.size() != b.size()) return false;
            for (const auto& [k, v] : a) {
                auto it = b.find(k);
                if (it == b.end() || !valueEquals(v, it->second, opts)) return false;
            }
            return true;
        } else if constexpr (HasTypeSchema<U>) {
            return structEquals(a, b, opts);
        } else {
            // Fallback: deterministic binary encoding comparison (handles variants & smart pointers).
            BinaryWriter& wa = scratchWriter(0, opts);
            BinaryWriter& wb = scratchWriter(1, opts);
            if (!wa.writeValue(a) || !wb.writeValue(b)) return false;
            return wa.buffer() == wb.buffer();
        }
    }

    template <typename T>
    struct EqualsVisitor : SchemaVisitorBase<EqualsVisitor<T>> {
        static constexpr bool kLightweightFieldMeta = true;
        static constexpr bool kNeedsFieldDefaults = false;

        const T& a;
        const T& b;
        const DeltaOptions& opts;
        bool equal = true;

        EqualsVisitor(const T& lhs, const T& rhs, const DeltaOptions& o) : a(lhs), b(rhs), opts(o) {}

        template <typename Owner, typename MemberT>
        void onField(const FieldInfo& info, MemberT Owner::* ptr, const MemberT* /*defaultVal*/) {
            if (!equal || hasFlag(info.flags, FieldFlags::Transient)) return;
            if (!valueEquals(a.*ptr, b.*ptr, opts)) {
                equal = false;
            }
        }
    };

    template <HasTypeSchema T>
    static bool structEquals(const T& a, const T& b, const DeltaOptions& opts) {
        EqualsVisitor<T> visitor(a, b, opts);
        describeType<T>(visitor);
        return visitor.equal;
    }

    // ---- scalar bit encoding ---------------------------------------------------------------
    static void putVarBits(BitWriter& w, uint64_t v) {
        while (v >= 0x80ULL) {
            w.writeBitsFast((v & 0x7FULL) | 0x80ULL, 8);
            v >>= 7U;
        }
        w.writeBitsFast(v, 8);
    }

    [[nodiscard]] static bool getVarBits(BitReader& r, uint64_t& out) {
        uint64_t result = 0;
        for (unsigned int i = 0; i < 10; ++i) {
            uint64_t group = 0;
            if (!r.tryReadBits(8, group)) return false;
            if (i == 9 && (group & 0xFEULL) != 0) return false;
            result |= (group & 0x7FULL) << (7U * i);
            if ((group & 0x80ULL) == 0) {
                out = result;
                return true;
            }
        }
        return false;
    }

    struct QuantSpec {
        bool enabled = false;
        double minValue = 0.0;
        double maxValue = 0.0;
        uint32_t bits = 0;
    };

    [[nodiscard]] static QuantSpec quantSpecFor(const FieldInfo* info, const DeltaOptions& opts) {
        QuantSpec q;
        if (!opts.quantizeRangedFloats || info == nullptr || !info->range.hasRange) return q;
        const RangeMeta& r = info->range;
        if (!std::isfinite(r.minValue) || !std::isfinite(r.maxValue) || !(r.maxValue > r.minValue) ||
            !std::isfinite(r.maxValue - r.minValue)) {
            return q; // e.g. .range(lowest(), max()): an "unbounded" editor range is never quantized
        }
        uint32_t bits = opts.quantizationBits;
        if (r.step > 0.0 && std::isfinite(r.step)) {
            const double steps = std::ceil((r.maxValue - r.minValue) / r.step);
            bits = steps >= 2147483647.0 ? 31U : bitsRequiredForRange(static_cast<uint64_t>(steps));
        }
        if (bits < 1U) bits = 1U;
        if (bits > 31U) bits = 31U;
        q.enabled = true;
        q.minValue = r.minValue;
        q.maxValue = r.maxValue;
        q.bits = bits;
        return q;
    }

    template <typename U>
    static void putScalar(BitWriter& w, const U& v, const FieldInfo* info, const DeltaOptions& opts) {
        if constexpr (std::is_same_v<U, bool>) {
            w.writeBit(v);
        } else if constexpr (std::is_enum_v<U>) {
            putScalar(w, static_cast<std::underlying_type_t<U>>(v), nullptr, opts);
        } else if constexpr (std::is_floating_point_v<U>) {
            const QuantSpec q = quantSpecFor(info, opts);
            if (q.enabled) {
                const double d = static_cast<double>(v);
                const bool inRange = std::isfinite(d) && d >= q.minValue && d <= q.maxValue;
                w.writeBit(inRange);
                if (inRange) {
                    const double norm = (d - q.minValue) / (q.maxValue - q.minValue);
                    const uint64_t maxQ = (1ULL << q.bits) - 1ULL;
                    uint64_t qv = static_cast<uint64_t>(std::llround(norm * static_cast<double>(maxQ)));
                    w.writeBitsFast(qv > maxQ ? maxQ : qv, q.bits);
                    return;
                }
            }
            if constexpr (std::is_same_v<U, float>) {
                w.writeBitsFast(floatToLeBits(v, opts.deterministic), 32);
            } else {
                w.writeBitsFast(doubleToLeBits(v, opts.deterministic), 64);
            }
        } else if constexpr (sizeof(U) <= 2) {
            using UU = std::make_unsigned_t<U>;
            w.writeBitsFast(static_cast<uint64_t>(static_cast<UU>(v)), static_cast<uint32_t>(sizeof(U) * 8U));
        } else if constexpr (std::is_signed_v<U>) {
            putVarBits(w, zigzagEncode(static_cast<int64_t>(v)));
        } else {
            putVarBits(w, static_cast<uint64_t>(v));
        }
    }

    template <typename U>
    [[nodiscard]] static bool getScalar(BitReader& r, U& v, const FieldInfo* info, const DeltaOptions& opts) {
        if constexpr (std::is_same_v<U, bool>) {
            return r.tryReadBit(v);
        } else if constexpr (std::is_enum_v<U>) {
            std::underlying_type_t<U> raw{};
            if (!getScalar(r, raw, nullptr, opts)) return false;
            v = static_cast<U>(raw);
            return true;
        } else if constexpr (std::is_floating_point_v<U>) {
            const QuantSpec q = quantSpecFor(info, opts);
            if (q.enabled) {
                bool inRange = false;
                if (!r.tryReadBit(inRange)) return false;
                if (inRange) {
                    uint64_t qv = 0;
                    if (!r.tryReadBits(q.bits, qv)) return false;
                    const uint64_t maxQ = (1ULL << q.bits) - 1ULL;
                    if (qv > maxQ) return false;
                    const double d = q.minValue +
                                     (static_cast<double>(qv) / static_cast<double>(maxQ)) * (q.maxValue - q.minValue);
                    v = static_cast<U>(d);
                    return true;
                }
            }
            if constexpr (std::is_same_v<U, float>) {
                uint64_t bits = 0;
                if (!r.tryReadBits(32, bits)) return false;
                v = leBitsToFloat(static_cast<uint32_t>(bits));
            } else {
                uint64_t bits = 0;
                if (!r.tryReadBits(64, bits)) return false;
                v = leBitsToDouble(bits);
            }
            return true;
        } else if constexpr (sizeof(U) <= 2) {
            using UU = std::make_unsigned_t<U>;
            uint64_t bits = 0;
            if (!r.tryReadBits(static_cast<uint32_t>(sizeof(U) * 8U), bits)) return false;
            v = static_cast<U>(static_cast<UU>(bits));
            return true;
        } else if constexpr (std::is_signed_v<U>) {
            uint64_t enc = 0;
            if (!getVarBits(r, enc)) return false;
            return checkedNarrowSigned<U>(zigzagDecode(enc), v);
        } else {
            uint64_t enc = 0;
            if (!getVarBits(r, enc)) return false;
            return checkedNarrowUnsigned<U>(enc, v);
        }
    }

    // ---- aligned CyKive value blobs (strings, maps, variants, pointers, ...) ----------------
    [[nodiscard]] static WriteOptions blobWriteOptions(const DeltaOptions& opts) {
        WriteOptions wo;
        wo.deterministic = opts.deterministic;
        wo.typeRegistry = opts.typeRegistry;
        wo.maxDepth = opts.limits.maxDepth;
        return wo;
    }

    // Per-thread scratch writers: blob encoding and blob-based equality reuse their buffers
    // instead of allocating a fresh BinaryWriter for every value.
    [[nodiscard]] static BinaryWriter& scratchWriter(size_t slot, const DeltaOptions& opts) {
        thread_local BinaryWriter writers[2];
        BinaryWriter& w = writers[slot];
        w.setOptions(blobWriteOptions(opts));
        w.reset();
        return w;
    }

    template <typename T>
    static Status writeBinaryBlobValue(const T& value, BitWriter& writer, const DeltaOptions& opts) {
        BinaryWriter& bw = scratchWriter(0, opts);
        Status st = bw.writeValue(value);
        if (!st) return st;
        const auto& bytes = bw.buffer();
        st = writer.writeVarUIntAligned(static_cast<uint64_t>(bytes.size()));
        if (!st) return st;
        return writer.writeBytesAligned(bytes);
    }

    template <typename T>
    static Status readBinaryBlobValue(T& out, BitReader& reader, const DeltaOptions& opts, uint32_t depth) {
        uint64_t byteLen = 0;
        Status st = reader.readVarUIntAligned(byteLen);
        if (!st) return st;
        if (byteLen > opts.limits.maxTotalAllocationBytes) {
            return Status::error(ErrorCode::AllocationLimitExceeded, "Delta blob exceeds allocation limit");
        }
        std::span<const uint8_t> slice;
        st = reader.readBytesAligned(static_cast<size_t>(byteLen), slice);
        if (!st) return st;

        ReadOptions ro;
        ro.limits = opts.limits;
        ro.typeRegistry = opts.typeRegistry;
        BinaryReader br(slice, ro);
        br.setBudget(reader.budget());
        // The blob is a self-contained value: decode it from depth 0, exactly as the writer
        // encoded it (the delta nesting is bounded separately by maxDepth).
        (void)depth;
        br.setDepth(0);
        // Views would point into the delta packet, which the caller usually frees right away.
        br.setAllowViews(false);
        st = br.readValue(wireTypeOf<T>(), out);
        reader.budget() = br.budget();
        if (!st) return st;
        if (br.remaining() != 0) {
            return Status::error(ErrorCode::InvalidFormat, "Trailing bytes in delta value blob");
        }
        return Status::ok();
    }

    // ---- write -------------------------------------------------------------------------------
    // Writes [changed:1][payload?] for one value and returns whether it changed.
    template <typename U>
    static bool writeValueDelta(
        const U& base,
        const U& cur,
        BitWriter& w,
        const DeltaOptions& opts,
        uint32_t depth,
        const FieldInfo* info,
        Status& err) {
        if (depth > opts.limits.maxDepth) {
            err = Status::error(ErrorCode::DepthLimitExceeded, "Delta write max depth exceeded");
            return false;
        }
        if constexpr (HasDeltaValueCodec<U>) {
            if (valueEquals(base, cur, opts)) {
                w.writeBit(false);
                return false;
            }
            w.writeBit(true);
            DeltaValueCodec<U>::write(cur, w);
            return true;
        } else if constexpr (kBitScalar<U>) {
            if (valueEquals(base, cur, opts)) {
                w.writeBit(false);
                return false;
            }
            w.writeBit(true);
            if constexpr (kDeltaInt<U>) {
                putIntDelta(w, base, cur);
            } else {
                putScalar(w, cur, info, opts);
            }
            return true;
        } else if constexpr (HasTypeSchema<U>) {
            // Speculative: write the nested body and roll back if nothing changed. Avoids a
            // separate deep equality pass per nesting level.
            const size_t mark = w.bitLength();
            w.writeBit(true);
            const bool changed = writeStructBody(base, cur, w, opts, depth + 1, err);
            if (!err.isOk()) return false;
            if (!changed) {
                w.truncateBits(mark);
                w.writeBit(false);
            }
            return changed;
        } else if constexpr (kIsStdVector<U> || kIsStdArray<U>) {
            if (valueEquals(base, cur, opts)) {
                w.writeBit(false);
                return false;
            }
            w.writeBit(true);
            bool canMask = cur.size() <= opts.maxPerElementMaskSize;
            if constexpr (kIsStdVector<U>) {
                canMask = canMask && base.size() == cur.size();
            }
            w.writeBit(canMask);
            if (canMask) {
                if constexpr (kIsStdVector<U>) {
                    // Element count lets the receiver detect a baseline of a different size.
                    putVarBits(w, static_cast<uint64_t>(cur.size()));
                }
                for (size_t i = 0; i < cur.size(); ++i) {
                    (void)writeValueDelta(base[i], cur[i], w, opts, depth + 1, nullptr, err);
                    if (!err.isOk()) return false;
                }
                return true;
            }
            err = writeBinaryBlobValue(cur, w, opts);
            return true;
        } else if constexpr (kIsMapLike<U>) {
            if (valueEquals(base, cur, opts)) {
                w.writeBit(false);
                return false;
            }
            w.writeBit(true);
            err = writeMapDiff(base, cur, w, opts);
            return true;
        } else {
            if (valueEquals(base, cur, opts)) {
                w.writeBit(false);
                return false;
            }
            w.writeBit(true);
            err = writeBinaryBlobValue(cur, w, opts);
            return true;
        }
    }

    template <typename U>
    static Status writeMapDiff(const U& baseVal, const U& curVal, BitWriter& writer, const DeltaOptions& opts) {
        using KeyT = typename U::key_type;
        // Deterministic map diff: removed keys + upserted (added/modified) entries.
        std::vector<KeyT> removedKeys;
        for (const auto* kv : sortedMapEntries(baseVal)) {
            if (curVal.find(kv->first) == curVal.end()) {
                removedKeys.push_back(kv->first);
            }
        }
        std::vector<const typename U::value_type*> upserted;
        for (const auto* kv : sortedMapEntries(curVal)) {
            auto it = baseVal.find(kv->first);
            if (it == baseVal.end() || !valueEquals(it->second, kv->second, opts)) {
                upserted.push_back(kv);
            }
        }
        Status st = writer.writeVarUIntAligned(static_cast<uint64_t>(removedKeys.size()));
        if (!st) return st;
        for (const auto& rk : removedKeys) {
            st = writeBinaryBlobValue(rk, writer, opts);
            if (!st) return st;
        }
        st = writer.writeVarUIntAligned(static_cast<uint64_t>(upserted.size()));
        if (!st) return st;
        for (const auto* kv : upserted) {
            st = writeBinaryBlobValue(kv->first, writer, opts);
            if (!st) return st;
            st = writeBinaryBlobValue(kv->second, writer, opts);
            if (!st) return st;
        }
        return Status::ok();
    }

    template <typename T>
    struct BodyWriteVisitor : SchemaVisitorBase<BodyWriteVisitor<T>> {
        static constexpr bool kLightweightFieldMeta = true;
        static constexpr bool kNeedsFieldDefaults = false;

        const T& base;
        const T& cur;
        BitWriter& w;
        const DeltaOptions& opts;
        uint32_t depth;
        Status& err;
        bool changed = false;

        BodyWriteVisitor(const T& b, const T& c, BitWriter& writer, const DeltaOptions& o, uint32_t d, Status& e)
            : base(b), cur(c), w(writer), opts(o), depth(d), err(e) {}

        template <typename Owner, typename MemberT>
        void onField(const FieldInfo& info, MemberT Owner::* ptr, const MemberT* /*defaultVal*/) {
            if (!err.isOk() || hasFlag(info.flags, FieldFlags::Transient)) return;
            if (writeValueDelta(base.*ptr, cur.*ptr, w, opts, depth, &info, err)) {
                changed = true;
            }
            if (!err.isOk()) {
                prependStatusPathField(err, info.name);
            }
        }
    };

    template <HasTypeSchema T>
    static bool writeStructBody(
        const T& base,
        const T& cur,
        BitWriter& w,
        const DeltaOptions& opts,
        uint32_t depth,
        Status& err) {
        if (depth > opts.limits.maxDepth) {
            err = Status::error(ErrorCode::DepthLimitExceeded, "Delta write max depth exceeded");
            return false;
        }
        BodyWriteVisitor<T> visitor(base, cur, w, opts, depth, err);
        describeType<T>(visitor);
        return visitor.changed;
    }

    // ---- apply -------------------------------------------------------------------------------
    // Reads [changed:1][payload?] for one value.
    template <typename U>
    static void applyValueDelta(
        U& target,
        BitReader& r,
        const DeltaOptions& opts,
        uint32_t depth,
        const FieldInfo* info,
        Status& err) {
        if (depth > opts.limits.maxDepth) {
            err = Status::error(ErrorCode::DepthLimitExceeded, "Delta apply max depth exceeded");
            return;
        }
        bool changed = false;
        if (!r.tryReadBit(changed)) {
            err = eof();
            return;
        }
        if (!changed) {
            return;
        }
        if constexpr (HasDeltaValueCodec<U>) {
            err = DeltaValueCodec<U>::read(target, r);
        } else if constexpr (kBitScalar<U>) {
            bool ok = false;
            if constexpr (kDeltaInt<U>) {
                ok = getIntDelta(r, target);
            } else {
                ok = getScalar(r, target, info, opts);
            }
            if (!ok) {
                err = Status::error(ErrorCode::InvalidFormat, "Truncated or out-of-range scalar in delta");
            }
        } else if constexpr (HasTypeSchema<U>) {
            applyStructBody(target, r, opts, depth + 1, err);
        } else if constexpr (kIsStdVector<U> || kIsStdArray<U>) {
            bool masked = false;
            if (!r.tryReadBit(masked)) {
                err = eof();
                return;
            }
            if (!masked) {
                err = readBinaryBlobValue(target, r, opts, depth);
                return;
            }
            if constexpr (kIsStdVector<U>) {
                uint64_t count = 0;
                if (!getVarBits(r, count)) {
                    err = eof();
                    return;
                }
                if (count > opts.maxPerElementMaskSize || count != static_cast<uint64_t>(target.size())) {
                    err = Status::error(
                        ErrorCode::DeltaIncompatible,
                        "Masked sequence delta does not match the target's element count (baseline mismatch)");
                    return;
                }
            } else {
                if (target.size() > opts.maxPerElementMaskSize) {
                    err = Status::error(ErrorCode::DeltaIncompatible, "Masked array delta exceeds maxPerElementMaskSize");
                    return;
                }
            }
            for (size_t i = 0; i < target.size(); ++i) {
                applyValueDelta(target[i], r, opts, depth + 1, nullptr, err);
                if (!err.isOk()) {
                    prependStatusPathIndex(err, i);
                    return;
                }
            }
        } else if constexpr (kIsMapLike<U>) {
            err = applyMapDiff(target, r, opts, depth);
        } else {
            err = readBinaryBlobValue(target, r, opts, depth);
        }
    }

    template <typename U>
    static Status applyMapDiff(U& targetVal, BitReader& reader, const DeltaOptions& opts, uint32_t depth) {
        using KeyT = typename U::key_type;
        using ValT = typename U::mapped_type;
        uint64_t removedCount = 0;
        Status st = reader.readVarUIntAligned(removedCount);
        if (!st) return st;
        if (removedCount > opts.limits.maxSequenceElements) {
            return Status::error(ErrorCode::LimitExceeded, "Delta map removedCount exceeds limit");
        }
        for (uint64_t i = 0; i < removedCount; ++i) {
            KeyT rk{};
            st = readBinaryBlobValue(rk, reader, opts, depth + 1);
            if (!st) return st;
            targetVal.erase(rk);
        }
        uint64_t upsertedCount = 0;
        st = reader.readVarUIntAligned(upsertedCount);
        if (!st) return st;
        if (upsertedCount > opts.limits.maxSequenceElements) {
            return Status::error(ErrorCode::LimitExceeded, "Delta map upsertedCount exceeds limit");
        }
        uint64_t mapReserve = 0;
        if (!AllocationBudget::multiplyChecked(upsertedCount, sizeof(KeyT) + sizeof(ValT), mapReserve)) {
            return Status::error(ErrorCode::LimitExceeded, "Delta map allocation overflow");
        }
        st = reader.budget().tryReserve(mapReserve);
        if (!st) return st;
        for (uint64_t i = 0; i < upsertedCount; ++i) {
            KeyT k{};
            ValT v{};
            st = readBinaryBlobValue(k, reader, opts, depth + 1);
            if (!st) return st;
            st = readBinaryBlobValue(v, reader, opts, depth + 1);
            if (!st) return st;
            targetVal.insert_or_assign(std::move(k), std::move(v));
        }
        return Status::ok();
    }

    template <typename T>
    struct BodyApplyVisitor : SchemaVisitorBase<BodyApplyVisitor<T>> {
        static constexpr bool kLightweightFieldMeta = true;
        static constexpr bool kNeedsFieldDefaults = false;

        T& target;
        BitReader& r;
        const DeltaOptions& opts;
        uint32_t depth;
        Status& err;

        BodyApplyVisitor(T& t, BitReader& reader, const DeltaOptions& o, uint32_t d, Status& e)
            : target(t), r(reader), opts(o), depth(d), err(e) {}

        template <typename Owner, typename MemberT>
        void onField(const FieldInfo& info, MemberT Owner::* ptr, const MemberT* /*defaultVal*/) {
            if (!err.isOk() || hasFlag(info.flags, FieldFlags::Transient)) return;
            applyValueDelta(target.*ptr, r, opts, depth, &info, err);
            if (!err.isOk()) {
                prependStatusPathField(err, info.name);
            }
        }
    };

    template <HasTypeSchema T>
    static void applyStructBody(T& target, BitReader& r, const DeltaOptions& opts, uint32_t depth, Status& err) {
        if (depth > opts.limits.maxDepth) {
            err = Status::error(ErrorCode::DepthLimitExceeded, "Delta apply max depth exceeded");
            return;
        }
        BodyApplyVisitor<T> visitor(target, r, opts, depth, err);
        describeType<T>(visitor);
    }
};

} // namespace cykive
