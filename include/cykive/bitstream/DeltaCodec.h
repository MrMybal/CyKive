#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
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
};

class DeltaCodec {
public:
    template <HasTypeSchema T>
    [[nodiscard]] static bool equals(const T& a, const T& b, const DeltaOptions& opts = {}) {
        return structEquals(a, b, opts);
    }

    template <HasTypeSchema T>
    [[nodiscard]] static Status writeDelta(
        const T& baseline,
        const T& current,
        BitWriter& writer,
        const DeltaOptions& opts = {}) {
        Status st = writer.writeBits(typeIdOf<T>(), 64);
        if (!st) return st;
        st = writer.writeBits(TypeSchema<T>::kVersion, 32);
        if (!st) return st;
        return writeStructDelta(baseline, current, writer, opts, 0);
    }

    template <HasTypeSchema T>
    [[nodiscard]] static Status applyDelta(
        T& target,
        BitReader& reader,
        const DeltaOptions& opts = {}) {
        uint64_t typeId = 0;
        uint64_t version = 0;
        Status st = reader.readBits(64, typeId);
        if (!st) return st;
        st = reader.readBits(32, version);
        if (!st) return st;
        if (typeId != typeIdOf<T>()) {
            return Status::error(ErrorCode::DeltaIncompatible, "Delta TypeId mismatch");
        }
        if (version != TypeSchema<T>::kVersion) {
            return Status::error(ErrorCode::DeltaIncompatible, "Delta SchemaVersion mismatch");
        }
        return applyStructDelta(target, reader, opts, 0);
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

    template <HasTypeSchema T>
    [[nodiscard]] static Status applyDeltaBytes(
        T& target,
        std::span<const uint8_t> deltaBytes,
        const DeltaOptions& opts = {}) {
        BitReader reader(deltaBytes, opts.limits);
        return applyDelta(target, reader, opts);
    }

private:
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
            WriteOptions wo;
            wo.deterministic = opts.deterministic;
            wo.typeRegistry = opts.typeRegistry;
            BinaryWriter wa(wo), wb(wo);
            if (!wa.writeValue(a) || !wb.writeValue(b)) return false;
            return wa.buffer() == wb.buffer();
        }
    }

    template <typename T>
    struct EqualsVisitor : SchemaVisitorBase<EqualsVisitor<T>> {
        const T& a;
        const T& b;
        const DeltaOptions& opts;
        bool equal = true;

        EqualsVisitor(const T& lhs, const T& rhs, const DeltaOptions& o)
            : a(lhs), b(rhs), opts(o) {}

        template <typename Owner, typename MemberT>
        void onField(FieldMeta& meta, MemberT Owner::* ptr, const MemberT* /*defaultVal*/) {
            if (!equal || hasFlag(meta.flags, FieldFlags::Transient)) return;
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

    template <typename T>
    static Status writeBinaryBlobValue(const T& value, BitWriter& writer, const DeltaOptions& opts) {
        WriteOptions wo;
        wo.deterministic = opts.deterministic;
        wo.typeRegistry = opts.typeRegistry;
        BinaryWriter bw(wo);
        Status st = bw.writeValue(value);
        if (!st) return st;
        const auto& bytes = bw.buffer();
        st = writer.writeVarUIntAligned(static_cast<uint64_t>(bytes.size()));
        if (!st) return st;
        return writer.writeBytesAligned(bytes);
    }

    template <typename T>
    static Status readBinaryBlobValue(T& out, BitReader& reader, const DeltaOptions& opts, uint32_t depth = 0) {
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
        br.setDepth(depth);
        st = br.readValue(wireTypeOf<T>(), out);
        reader.budget() = br.budget();
        return st;
    }

    template <typename T>
    static Status writeFieldDelta(
        const T& baseVal,
        const T& curVal,
        BitWriter& writer,
        const DeltaOptions& opts,
        uint32_t depth) {
        if (depth > opts.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Delta write max depth exceeded");
        }
        using U = std::remove_cvref_t<T>;
        if constexpr (HasTypeSchema<U>) {
            return writeStructDelta(baseVal, curVal, writer, opts, depth + 1);
        } else if constexpr (kIsStdVector<U>) {
            const bool canMask =
                (baseVal.size() == curVal.size()) && (curVal.size() <= opts.maxPerElementMaskSize);
            writer.writeBit(canMask);
            if (canMask) {
                std::vector<uint8_t> dirty(curVal.size(), 0);
                for (size_t i = 0; i < curVal.size(); ++i) {
                    const bool changed = !valueEquals(baseVal[i], curVal[i], opts);
                    dirty[i] = changed ? 1 : 0;
                    writer.writeBit(changed);
                }
                for (size_t i = 0; i < curVal.size(); ++i) {
                    if (dirty[i]) {
                        Status st = writeFieldDelta(baseVal[i], curVal[i], writer, opts, depth + 1);
                        if (!st) return st;
                    }
                }
                return Status::ok();
            }
            return writeBinaryBlobValue(curVal, writer, opts);
        } else if constexpr (kIsStdArray<U>) {
            const bool canMask = curVal.size() <= opts.maxPerElementMaskSize;
            writer.writeBit(canMask);
            if (canMask) {
                std::vector<uint8_t> dirty(curVal.size(), 0);
                for (size_t i = 0; i < curVal.size(); ++i) {
                    const bool changed = !valueEquals(baseVal[i], curVal[i], opts);
                    dirty[i] = changed ? 1 : 0;
                    writer.writeBit(changed);
                }
                for (size_t i = 0; i < curVal.size(); ++i) {
                    if (dirty[i]) {
                        Status st = writeFieldDelta(baseVal[i], curVal[i], writer, opts, depth + 1);
                        if (!st) return st;
                    }
                }
                return Status::ok();
            }
            return writeBinaryBlobValue(curVal, writer, opts);
        } else if constexpr (kIsMapLike<U>) {
            using KeyT = typename U::key_type;
            // Encode deterministic map diff: removed keys + upserted (added/modified) entries.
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
        } else {
            return writeBinaryBlobValue(curVal, writer, opts);
        }
    }

    template <typename T>
    static Status applyFieldDelta(
        T& targetVal,
        BitReader& reader,
        const DeltaOptions& opts,
        uint32_t depth) {
        if (depth > opts.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Delta apply max depth exceeded");
        }
        using U = std::remove_cvref_t<T>;
        if constexpr (HasTypeSchema<U>) {
            return applyStructDelta(targetVal, reader, opts, depth + 1);
        } else if constexpr (kIsStdVector<U>) {
            bool masked = false;
            Status st = reader.readBit(masked);
            if (!st) return st;
            if (masked) {
                std::vector<uint8_t> dirty(targetVal.size(), 0);
                for (size_t i = 0; i < targetVal.size(); ++i) {
                    bool bit = false;
                    st = reader.readBit(bit);
                    if (!st) return st;
                    dirty[i] = bit ? 1 : 0;
                }
                for (size_t i = 0; i < targetVal.size(); ++i) {
                    if (dirty[i]) {
                        st = applyFieldDelta(targetVal[i], reader, opts, depth + 1);
                        if (!st) return st;
                    }
                }
                return Status::ok();
            }
            return readBinaryBlobValue(targetVal, reader, opts, depth);
        } else if constexpr (kIsStdArray<U>) {
            bool masked = false;
            Status st = reader.readBit(masked);
            if (!st) return st;
            if (masked) {
                std::vector<uint8_t> dirty(targetVal.size(), 0);
                for (size_t i = 0; i < targetVal.size(); ++i) {
                    bool bit = false;
                    st = reader.readBit(bit);
                    if (!st) return st;
                    dirty[i] = bit ? 1 : 0;
                }
                for (size_t i = 0; i < targetVal.size(); ++i) {
                    if (dirty[i]) {
                        st = applyFieldDelta(targetVal[i], reader, opts, depth + 1);
                        if (!st) return st;
                    }
                }
                return Status::ok();
            }
            return readBinaryBlobValue(targetVal, reader, opts, depth);
        } else if constexpr (kIsMapLike<U>) {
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
            if (!AllocationBudget::multiplyChecked(
                    upsertedCount, sizeof(KeyT) + sizeof(ValT), mapReserve)) {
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
        } else {
            return readBinaryBlobValue(targetVal, reader, opts, depth);
        }
    }

    template <typename T>
    struct MaskCollectVisitor : SchemaVisitorBase<MaskCollectVisitor<T>> {
        const T& baseline;
        const T& current;
        const DeltaOptions& opts;
        std::vector<bool>& dirtyFlags;

        MaskCollectVisitor(const T& b, const T& c, const DeltaOptions& o, std::vector<bool>& d)
            : baseline(b), current(c), opts(o), dirtyFlags(d) {}

        template <typename Owner, typename MemberT>
        void onField(FieldMeta& meta, MemberT Owner::* ptr, const MemberT* /*defaultVal*/) {
            if (hasFlag(meta.flags, FieldFlags::Transient)) return;
            dirtyFlags.push_back(!valueEquals(baseline.*ptr, current.*ptr, opts));
        }
    };

    template <typename T>
    struct PayloadWriteVisitor : SchemaVisitorBase<PayloadWriteVisitor<T>> {
        const T& baseline;
        const T& current;
        BitWriter& writer;
        const DeltaOptions& opts;
        const std::vector<bool>& dirtyFlags;
        uint32_t depth;
        size_t fieldIdx = 0;
        Status& err;

        PayloadWriteVisitor(
            const T& b,
            const T& c,
            BitWriter& w,
            const DeltaOptions& o,
            const std::vector<bool>& d,
            uint32_t dep,
            Status& e)
            : baseline(b), current(c), writer(w), opts(o), dirtyFlags(d), depth(dep), err(e) {}

        template <typename Owner, typename MemberT>
        void onField(FieldMeta& meta, MemberT Owner::* ptr, const MemberT* /*defaultVal*/) {
            if (!err.isOk() || hasFlag(meta.flags, FieldFlags::Transient)) return;
            const bool dirty = dirtyFlags[fieldIdx++];
            if (dirty) {
                Status st = writeFieldDelta(baseline.*ptr, current.*ptr, writer, opts, depth);
                if (!st) err = std::move(st);
            }
        }
    };

    template <HasTypeSchema T>
    static Status writeStructDelta(
        const T& baseline,
        const T& current,
        BitWriter& writer,
        const DeltaOptions& opts,
        uint32_t depth) {
        if (depth > opts.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Delta write max depth exceeded");
        }
        std::vector<bool> dirtyFlags;
        MaskCollectVisitor<T> maskVisitor(baseline, current, opts, dirtyFlags);
        describeType<T>(maskVisitor);

        bool anyDirty = false;
        for (bool d : dirtyFlags) {
            if (d) {
                anyDirty = true;
                break;
            }
        }
        writer.writeBit(anyDirty);
        if (!anyDirty) {
            return Status::ok();
        }
        for (bool d : dirtyFlags) {
            writer.writeBit(d);
        }

        Status err = Status::ok();
        PayloadWriteVisitor<T> writeVisitor(baseline, current, writer, opts, dirtyFlags, depth, err);
        describeType<T>(writeVisitor);
        return err;
    }

    template <typename T>
    struct FieldCountVisitor : SchemaVisitorBase<FieldCountVisitor<T>> {
        size_t count = 0;

        template <typename Owner, typename MemberT>
        void onField(FieldMeta& meta, MemberT Owner::* /*ptr*/, const MemberT* /*defaultVal*/) {
            if (!hasFlag(meta.flags, FieldFlags::Transient)) {
                ++count;
            }
        }
    };

    template <typename T>
    struct PayloadApplyVisitor : SchemaVisitorBase<PayloadApplyVisitor<T>> {
        T& target;
        BitReader& reader;
        const DeltaOptions& opts;
        const std::vector<bool>& dirtyFlags;
        uint32_t depth;
        size_t fieldIdx = 0;
        Status& err;

        PayloadApplyVisitor(
            T& t,
            BitReader& r,
            const DeltaOptions& o,
            const std::vector<bool>& d,
            uint32_t dep,
            Status& e)
            : target(t), reader(r), opts(o), dirtyFlags(d), depth(dep), err(e) {}

        template <typename Owner, typename MemberT>
        void onField(FieldMeta& meta, MemberT Owner::* ptr, const MemberT* /*defaultVal*/) {
            if (!err.isOk() || hasFlag(meta.flags, FieldFlags::Transient)) return;
            const bool dirty = dirtyFlags[fieldIdx++];
            if (dirty) {
                Status st = applyFieldDelta(target.*ptr, reader, opts, depth);
                if (!st) err = std::move(st);
            }
        }
    };

    template <HasTypeSchema T>
    static Status applyStructDelta(
        T& target,
        BitReader& reader,
        const DeltaOptions& opts,
        uint32_t depth) {
        if (depth > opts.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "Delta apply max depth exceeded");
        }
        bool anyDirty = false;
        Status st = reader.readBit(anyDirty);
        if (!st) return st;
        if (!anyDirty) {
            return Status::ok();
        }

        FieldCountVisitor<T> counter;
        describeType<T>(counter);

        std::vector<bool> dirtyFlags(counter.count, false);
        for (size_t i = 0; i < counter.count; ++i) {
            bool bit = false;
            st = reader.readBit(bit);
            if (!st) return st;
            dirtyFlags[i] = bit;
        }

        Status err = Status::ok();
        PayloadApplyVisitor<T> applyVisitor(target, reader, opts, dirtyFlags, depth, err);
        describeType<T>(applyVisitor);
        return err;
    }
};

} // namespace cykive
