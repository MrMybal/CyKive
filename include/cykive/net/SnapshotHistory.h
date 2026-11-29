#pragma once

// Netcode snapshot helpers built on DeltaCodec's public API (header-only, no extra dependency).
//
//   SnapshotHistory<T>   fixed-capacity ring of (tick, std::vector<T>) snapshots plus, on the
//                        server, the last tick each client acknowledged (its delta baseline).
//   encodeSnapshot       writes one snapshot packet, as a delta against a baseline snapshot
//                        when one is given, otherwise as a full snapshot.
//   decodeSnapshot       reads a packet, applies it on top of the referenced baseline taken
//                        from the receiver's history and stores the result in that history.
//
// Packet layout (BitWriter, LSB first):
//   [hasBaseline:1] [baselineTick:32 when hasBaseline] [tick:32] [entityCount:varint]
//   [DeltaCodec header: TypeId/SchemaVersion fingerprint, 32 bits, once per packet]
//   entityCount x DeltaCodec::writeDeltaBody(baseline[i], current[i])
// The varint is little-endian groups of 7 bits, each followed by a continuation bit.
//
// A full snapshot is a delta against a default-constructed T, so T's default constructor must
// produce the same value on both ends (fields equal to their default cost a single bit).
//
// Entities are identified by their index in the vector. When the entity count changes, the
// encoder falls back to a full snapshot automatically; if entities are reordered, added or
// removed in the middle, send a full snapshot (pass no baseline) or keep a stable id -> index
// mapping in the application so indices stay meaningful between ticks.
//
// Ticks are uint32_t and must be strictly increasing; wraparound is not handled (at 60 Hz a
// uint32 tick lasts ~2.2 years; restart the session or reset the histories before it wraps).
// Use the same history capacity on the server and the clients: a baseline the client already
// evicted is reported as DeltaIncompatible and the client must wait for a full snapshot (the
// server sends one automatically once that baseline leaves its own history too).
//
// Allocation: with a reused BitWriter whose buffer already grew, encodeSnapshot itself does
// not allocate (DeltaCodec may still allocate for blob-encoded fields such as strings or maps).
// Pushing into the history copies the snapshot into a ring slot, reusing that slot's storage.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "cykive/bitstream/BitReader.h"
#include "cykive/bitstream/BitWriter.h"
#include "cykive/bitstream/DeltaCodec.h"
#include "cykive/core/Limits.h"
#include "cykive/core/Status.h"
#include "cykive/reflect/Schema.h"

namespace cykive::net {

template <HasTypeSchema T>
class SnapshotHistory {
public:
    using Snapshot = std::vector<T>;
    static constexpr size_t kDefaultCapacity = 64;

    // A capacity of 0 is treated as 1.
    explicit SnapshotHistory(size_t capacity = kDefaultCapacity)
        : slots_(capacity == 0 ? 1 : capacity) {}

    [[nodiscard]] size_t capacity() const noexcept { return slots_.size(); }
    [[nodiscard]] size_t size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }

    // Stores a snapshot, evicting the oldest one when full. `tick` must be greater than the
    // latest stored tick, otherwise InvalidArgument is returned and nothing changes.
    [[nodiscard]] Status push(uint32_t tick, const Snapshot& state) {
        Status st = checkTick(tick);
        if (!st) return st;
        slots_[claimSlot(tick)].state = state;
        return Status::ok();
    }

    [[nodiscard]] Status push(uint32_t tick, Snapshot&& state) {
        Status st = checkTick(tick);
        if (!st) return st;
        slots_[claimSlot(tick)].state = std::move(state);
        return Status::ok();
    }

    // Snapshot stored for `tick`, or nullptr when it was never stored or has been evicted.
    // The pointer stays valid until the next push or clear().
    [[nodiscard]] const Snapshot* find(uint32_t tick) const noexcept {
        size_t lo = 0;
        size_t hi = size_;
        while (lo < hi) { // ticks are strictly increasing from oldest to newest
            const size_t mid = lo + (hi - lo) / 2;
            const Slot& s = at(mid);
            if (s.tick == tick) return &s.state;
            if (s.tick < tick) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        return nullptr;
    }

    [[nodiscard]] bool contains(uint32_t tick) const noexcept { return find(tick) != nullptr; }

    [[nodiscard]] const Snapshot* latest() const noexcept {
        return size_ == 0 ? nullptr : &at(size_ - 1).state;
    }

    [[nodiscard]] std::optional<uint32_t> latestTick() const noexcept {
        if (size_ == 0) return std::nullopt;
        return at(size_ - 1).tick;
    }

    [[nodiscard]] std::optional<uint32_t> oldestTick() const noexcept {
        if (size_ == 0) return std::nullopt;
        return at(0).tick;
    }

    // Drops every snapshot and every client acknowledgement (use after a tick restart, e.g. a
    // new match: stale acks must not select a baseline the client never received).
    void clear() noexcept {
        head_ = 0;
        size_ = 0;
        acked_.clear();
    }

    // ---- Per-client baselines (server side) -------------------------------------------------
    // Records that `clientId` received `tick`. Only acknowledgements of ticks still in the
    // history that are newer than the client's current one are kept (late, duplicate and
    // out-of-order acks are ignored). Returns true when the client's baseline advanced.
    bool acknowledge(uint32_t clientId, uint32_t tick) {
        if (!contains(tick)) return false;
        auto it = acked_.find(clientId);
        if (it == acked_.end()) {
            acked_.emplace(clientId, tick);
            return true;
        }
        if (tick <= it->second) return false;
        it->second = tick;
        return true;
    }

    // Tick to use as delta baseline for `clientId`: its latest acknowledged tick, when that
    // snapshot is still in the history. std::nullopt means "send a full snapshot".
    [[nodiscard]] std::optional<uint32_t> baselineTick(uint32_t clientId) const {
        auto it = acked_.find(clientId);
        if (it == acked_.end() || !contains(it->second)) return std::nullopt;
        return it->second;
    }

    void forgetClient(uint32_t clientId) { acked_.erase(clientId); }

private:
    struct Slot {
        uint32_t tick = 0;
        Snapshot state;
    };

    [[nodiscard]] const Slot& at(size_t logicalIndex) const noexcept {
        return slots_[(head_ + logicalIndex) % slots_.size()];
    }

    [[nodiscard]] Status checkTick(uint32_t tick) const {
        if (size_ != 0 && tick <= at(size_ - 1).tick) {
            return Status::error(
                ErrorCode::InvalidArgument,
                "SnapshotHistory ticks must be strictly increasing (stale, duplicate or wrapped tick)");
        }
        return Status::ok();
    }

    // Returns the physical slot that receives the new snapshot, evicting the oldest when full.
    size_t claimSlot(uint32_t tick) noexcept {
        size_t idx = 0;
        if (size_ < slots_.size()) {
            idx = (head_ + size_) % slots_.size();
            ++size_;
        } else {
            idx = head_;
            head_ = (head_ + 1) % slots_.size();
        }
        slots_[idx].tick = tick;
        return idx;
    }

    std::vector<Slot> slots_;
    size_t head_ = 0;
    size_t size_ = 0;
    std::unordered_map<uint32_t, uint32_t> acked_;
};

struct SnapshotPacketInfo {
    bool hasBaseline = false;
    uint32_t baselineTick = 0;
    uint32_t tick = 0;
    uint64_t entityCount = 0;
};

namespace detail {

inline void writeSnapshotVarUInt(BitWriter& w, uint64_t v) {
    while (v >= 0x80U) {
        w.writeBitsFast((v & 0x7FU) | 0x80U, 8);
        v >>= 7U;
    }
    w.writeBitsFast(v, 8);
}

[[nodiscard]] inline bool readSnapshotVarUInt(BitReader& r, uint64_t& out) noexcept {
    out = 0;
    for (uint32_t shift = 0; shift < 64; shift += 7) {
        uint64_t group = 0;
        if (!r.tryReadBits(8, group)) return false;
        const uint64_t payload = group & 0x7FU;
        if (shift == 63 && payload > 1) return false; // would overflow 64 bits
        out |= payload << shift;
        if ((group & 0x80U) == 0) return true;
    }
    return false;
}

template <typename T>
[[nodiscard]] const T& defaultSnapshotValue() {
    static const T value{};
    return value;
}

} // namespace detail

// Writes one snapshot packet for `tick`. With `baseline` (the snapshot the receiver stored for
// `baselineTick`) each entity is sent as a delta against it; without one, or when the entity
// count differs from the baseline's, a full snapshot is written (delta against T{}).
// On error the writer is restored to its previous length.
template <HasTypeSchema T>
[[nodiscard]] Status encodeSnapshot(
    uint32_t tick,
    const std::vector<T>& current,
    const std::type_identity_t<std::vector<T>>* baseline, // non-deduced: nullptr is accepted
    uint32_t baselineTick,
    BitWriter& writer,
    const DeltaOptions& opts = {}) {
    if (baseline != nullptr && baselineTick >= tick) {
        return Status::error(ErrorCode::InvalidArgument, "Snapshot baseline tick must be older than the snapshot tick");
    }
    const bool useBaseline = baseline != nullptr && baseline->size() == current.size();
    const size_t mark = writer.bitLength();

    writer.writeBit(useBaseline);
    if (useBaseline) {
        writer.writeBitsFast(baselineTick, 32);
    }
    writer.writeBitsFast(tick, 32);
    detail::writeSnapshotVarUInt(writer, static_cast<uint64_t>(current.size()));
    DeltaCodec::writeDeltaHeader<T>(writer);

    const T& fallback = detail::defaultSnapshotValue<T>();
    for (size_t i = 0; i < current.size(); ++i) {
        const T& base = useBaseline ? (*baseline)[i] : fallback;
        Status st = DeltaCodec::writeDeltaBody(base, current[i], writer, opts);
        if (!st) {
            writer.truncateBits(mark);
            prependStatusPathIndex(st, i);
            return st;
        }
    }
    return Status::ok();
}

// Server convenience: delta against the client's acknowledged baseline when `history` still
// holds it, full snapshot otherwise. `history` is the server's history of sent snapshots.
template <HasTypeSchema T>
[[nodiscard]] Status encodeSnapshotForClient(
    const SnapshotHistory<T>& history,
    uint32_t clientId,
    uint32_t tick,
    const std::vector<T>& current,
    BitWriter& writer,
    const DeltaOptions& opts = {}) {
    const std::optional<uint32_t> baseTick = history.baselineTick(clientId);
    const std::vector<T>* baseline = baseTick ? history.find(*baseTick) : nullptr;
    return encodeSnapshot(tick, current, baseline, baseTick.value_or(0U), writer, opts);
}

namespace detail {

// Decodes one packet into `next` without touching `history`.
template <HasTypeSchema T>
[[nodiscard]] Status decodeSnapshotState(
    BitReader& reader,
    const SnapshotHistory<T>& history,
    const DeltaOptions& opts,
    SnapshotPacketInfo& info,
    std::vector<T>& next) {
    const auto eof = [] {
        return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF in snapshot packet header");
    };
    uint64_t bits = 0;
    if (!reader.tryReadBit(info.hasBaseline)) return eof();
    if (info.hasBaseline) {
        if (!reader.tryReadBits(32, bits)) return eof();
        info.baselineTick = static_cast<uint32_t>(bits);
    }
    if (!reader.tryReadBits(32, bits)) return eof();
    info.tick = static_cast<uint32_t>(bits);
    if (!readSnapshotVarUInt(reader, info.entityCount)) return eof();

    Status st = DeltaCodec::readDeltaHeader<T>(reader);
    if (!st) return st;

    if (const auto latest = history.latestTick(); latest && info.tick <= *latest) {
        return Status::error(ErrorCode::InvalidArgument, "Stale or duplicate snapshot tick");
    }
    if (info.hasBaseline && info.baselineTick >= info.tick) {
        return Status::error(ErrorCode::InvalidFormat, "Snapshot baseline tick is not older than its tick");
    }
    // Every entity body takes at least one bit: reject impossible counts before allocating.
    if (info.entityCount > opts.limits.maxSequenceElements ||
        info.entityCount > static_cast<uint64_t>(reader.bitsRemaining())) {
        return Status::error(ErrorCode::LimitExceeded, "Snapshot entity count exceeds limits or packet size");
    }

    if (info.hasBaseline) {
        const std::vector<T>* base = history.find(info.baselineTick);
        if (base == nullptr) {
            return Status::error(ErrorCode::DeltaIncompatible, "Snapshot baseline tick is unknown or was evicted");
        }
        if (static_cast<uint64_t>(base->size()) != info.entityCount) {
            return Status::error(ErrorCode::DeltaIncompatible, "Snapshot entity count differs from its baseline");
        }
        next = *base;
    } else {
        uint64_t bytes = 0;
        if (!AllocationBudget::multiplyChecked(info.entityCount, sizeof(T), bytes)) {
            return Status::error(ErrorCode::LimitExceeded, "Snapshot allocation overflow");
        }
        st = reader.budget().tryReserve(bytes);
        if (!st) return st;
        next.clear();
        next.resize(static_cast<size_t>(info.entityCount));
    }

    for (size_t i = 0; i < next.size(); ++i) {
        st = DeltaCodec::applyDeltaBody(next[i], reader, opts);
        if (!st) {
            prependStatusPathIndex(st, i);
            return st;
        }
    }
    return Status::ok();
}

} // namespace detail

// Reads one snapshot packet and stores the decoded snapshot in `history` under its tick.
// Errors (history left unchanged):
//   DeltaIncompatible  baseline tick not in `history`, entity count differs from the baseline,
//                      or TypeId/SchemaVersion fingerprint mismatch;
//   InvalidArgument    tick not newer than history.latestTick() (stale/duplicate packet: drop it);
//   InvalidFormat / UnexpectedEof / LimitExceeded / AllocationLimitExceeded for malformed,
//                      truncated or hostile packets.
// The reader is left after the packet; trailing data is the caller's business (see
// decodeSnapshotBytes for a complete-buffer variant).
template <HasTypeSchema T>
[[nodiscard]] Status decodeSnapshot(
    BitReader& reader,
    SnapshotHistory<T>& history,
    const DeltaOptions& opts = {},
    SnapshotPacketInfo* outInfo = nullptr) {
    SnapshotPacketInfo info;
    std::vector<T> next;
    Status st = detail::decodeSnapshotState(reader, history, opts, info, next);
    if (!st) return st;
    st = history.push(info.tick, std::move(next));
    if (!st) return st;
    if (outInfo != nullptr) *outInfo = info;
    return Status::ok();
}

// decodeSnapshot over a complete packet buffer: anything but zero padding after the packet is
// rejected with InvalidFormat, before the history is modified.
template <HasTypeSchema T>
[[nodiscard]] Status decodeSnapshotBytes(
    std::span<const uint8_t> packet,
    SnapshotHistory<T>& history,
    const DeltaOptions& opts = {},
    SnapshotPacketInfo* outInfo = nullptr) {
    BitReader reader(packet, opts.limits);
    SnapshotPacketInfo info;
    std::vector<T> next;
    Status st = detail::decodeSnapshotState(reader, history, opts, info, next);
    if (!st) return st;
    if (!reader.atPaddedEnd()) {
        return Status::error(ErrorCode::InvalidFormat, "Trailing data after snapshot packet");
    }
    st = history.push(info.tick, std::move(next));
    if (!st) return st;
    if (outInfo != nullptr) *outInfo = info;
    return Status::ok();
}

} // namespace cykive::net
