#pragma once

// Netcode snapshot helpers built on DeltaCodec's public API (header-only, no extra dependency).
//
//   SnapshotEntity<T>    one entity of a snapshot: a stable uint32 id plus its state.
//   Snapshot<T>          std::vector<SnapshotEntity<T>>, sorted by strictly increasing id.
//   SnapshotHistory<T>   fixed-capacity ring of (tick, Snapshot<T>) plus, on the server, the
//                        last tick each client acknowledged (its delta baseline).
//   encodeSnapshot       writes one snapshot packet, as a delta against a baseline snapshot
//                        when one is given, otherwise as a full snapshot.
//   decodeSnapshot       reads a packet, applies it on top of the referenced baseline taken
//                        from the receiver's history and stores the result in that history.
//
// Entities are matched by id, never by position: spawning and despawning entities keeps the
// packet a delta. Relative to the baseline, a packet lists the removed entities, then every
// current entity, either "existing" (delta body against the baseline entity with the same id;
// an unchanged entity costs 1 bit, 2 while spawned entities remain to be interleaved) or "new"
// (its id plus a delta body against a default-constructed T). T's default constructor must
// therefore produce the same value on both ends. A full snapshot is a packet whose baseline is
// the empty snapshot: every entity is "new".
//
// Packet layout (BitWriter, LSB first; gamma(v) = Elias gamma code of v + 1, written as
// (n-1) zero bits, a one bit, then the n-1 low bits of v + 1, where n = bit_width(v + 1);
// gamma(0) is a single bit):
//   [hasBaseline:1] [baselineTick:32 when hasBaseline] [tick:32]
//   [DeltaCodec header: TypeId/SchemaVersion fingerprint, 32 bits, once per packet]
//   when hasBaseline: [removedCount:gamma] removedCount x [gamma(position gap)]
//       positions index the baseline snapshot, ascending; gap = position - (previous + 1)
//   [spawnedCount:gamma]
//   then, for each entity of the snapshot in ascending id order:
//       [isNew:1]   only while both spawned and kept entities remain (otherwise implied)
//       new:        [gamma(id - (previousId + 1))] (previousId + 1 = 0 for the first entity)
//                   DeltaCodec::writeDeltaBody(T{}, state)
//       existing:   the id is the next kept baseline entity's id;
//                   DeltaCodec::writeDeltaBody(baselineState, state)
//
// Ticks are uint32_t compared with serial-number arithmetic (RFC 1982 style): `a` is newer
// than `b` when int32_t(a - b) > 0, so ticks may wrap around 0xFFFFFFFF -> 0. Every tick that
// is compared (pushed ticks, baselines, acknowledgements) must lie within less than 2^31 ticks
// of the others (~1.1 years at 60 Hz); a history drops entries that fall half a range behind
// the newest tick. A receiver that falls more than 2^31 ticks behind sees every packet as
// stale and must clear() its history.
// Use the same history capacity on the server and the clients: a baseline the client already
// evicted is reported as DeltaIncompatible and the client must wait for a full snapshot (the
// server sends one automatically once that baseline leaves its own history too).
//
// Allocation: with a reused BitWriter whose buffer already grew, encodeSnapshot itself does
// not allocate. Decoding writes into a spare ring slot (the history keeps capacity + 1
// snapshots of storage) by copy-assignment, so once every slot has held a snapshot of the
// same size, decoding a packet with an unchanged entity set does not allocate either
// (DeltaCodec may still allocate for changed blob-encoded fields such as strings or maps).
// A failed decode leaves the visible history unchanged: only the spare slot is overwritten.

#include <algorithm>
#include <bit>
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

// Serial-number comparison: true when tick `a` is newer than tick `b` (int32_t(a - b) > 0).
// Meaningful only when both ticks are less than 2^31 apart.
[[nodiscard]] constexpr bool isTickNewer(uint32_t a, uint32_t b) noexcept {
    return static_cast<int32_t>(a - b) > 0;
}

template <typename T>
struct SnapshotEntity {
    uint32_t id = 0;
    T state{};
};

// Entities sorted by strictly increasing id.
template <typename T>
using Snapshot = std::vector<SnapshotEntity<T>>;

// True when the ids of `snapshot` are strictly increasing (required by every function here).
template <typename T>
[[nodiscard]] bool hasAscendingIds(const Snapshot<T>& snapshot) noexcept {
    for (size_t i = 1; i < snapshot.size(); ++i) {
        if (snapshot[i - 1].id >= snapshot[i].id) return false;
    }
    return true;
}

// State of entity `id` in `snapshot` (binary search), or nullptr when it is absent.
template <typename T>
[[nodiscard]] const T* findEntity(const Snapshot<T>& snapshot, uint32_t id) noexcept {
    auto it = std::lower_bound(
        snapshot.begin(), snapshot.end(), id,
        [](const SnapshotEntity<T>& e, uint32_t key) { return e.id < key; });
    return (it != snapshot.end() && it->id == id) ? &it->state : nullptr;
}

namespace detail {
struct SnapshotDecoder;
}

template <HasTypeSchema T>
class SnapshotHistory {
public:
    using Entity = SnapshotEntity<T>;
    using Snapshot = net::Snapshot<T>;
    static constexpr size_t kDefaultCapacity = 64;

    // A capacity of 0 is treated as 1. One extra slot is allocated as decode scratch.
    explicit SnapshotHistory(size_t capacity = kDefaultCapacity)
        : capacity_(capacity == 0 ? 1 : capacity), slots_(capacity_ + 1) {}

    [[nodiscard]] size_t capacity() const noexcept { return capacity_; }
    [[nodiscard]] size_t size() const noexcept { return size_; }
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }

    // Stores a snapshot, evicting the oldest one when full. `tick` must be newer than the
    // latest stored tick (serial arithmetic) and the ids strictly increasing, otherwise
    // InvalidArgument is returned and nothing changes. The copy reuses a ring slot's storage.
    [[nodiscard]] Status push(uint32_t tick, const Snapshot& state) {
        Status st = checkPush(tick, state);
        if (!st) return st;
        spare() = state;
        commitSpare(tick);
        return Status::ok();
    }

    [[nodiscard]] Status push(uint32_t tick, Snapshot&& state) {
        Status st = checkPush(tick, state);
        if (!st) return st;
        spare() = std::move(state);
        commitSpare(tick);
        return Status::ok();
    }

    // Snapshot stored for `tick`, or nullptr when it was never stored or has been evicted.
    // The pointer stays valid until the next push, successful decode or clear().
    [[nodiscard]] const Snapshot* find(uint32_t tick) const noexcept {
        if (size_ == 0) return nullptr;
        // Offsets from the oldest tick are strictly increasing and below 2^31 (see commitSpare).
        const uint32_t base = at(0).tick;
        const uint32_t key = tick - base;
        size_t lo = 0;
        size_t hi = size_;
        while (lo < hi) {
            const size_t mid = lo + (hi - lo) / 2;
            const Slot& s = at(mid);
            const uint32_t off = s.tick - base;
            if (off == key) return &s.state;
            if (off < key) {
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
    // new match: stale acks must not select a baseline the client never received). Slot
    // storage is kept for reuse.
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
        // An acknowledged tick that left the history is older than everything it holds.
        if (contains(it->second) && !isTickNewer(tick, it->second)) return false;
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
    friend struct detail::SnapshotDecoder;

    struct Slot {
        uint32_t tick = 0;
        Snapshot state;
    };

    [[nodiscard]] const Slot& at(size_t logicalIndex) const noexcept {
        return slots_[(head_ + logicalIndex) % slots_.size()];
    }

    [[nodiscard]] Status checkTick(uint32_t tick) const {
        if (size_ != 0 && !isTickNewer(tick, at(size_ - 1).tick)) {
            return Status::error(
                ErrorCode::InvalidArgument,
                "SnapshotHistory ticks must be newer than the latest stored tick (stale or duplicate tick)");
        }
        return Status::ok();
    }

    [[nodiscard]] Status checkPush(uint32_t tick, const Snapshot& state) const {
        Status st = checkTick(tick);
        if (!st) return st;
        if (!hasAscendingIds(state)) {
            return Status::error(ErrorCode::InvalidArgument, "Snapshot entity ids must be strictly increasing");
        }
        return Status::ok();
    }

    // The slot after the newest one is never visible: decode and push write there first.
    [[nodiscard]] Snapshot& spare() noexcept { return slots_[(head_ + size_) % slots_.size()].state; }

    // Publishes the spare slot under `tick` (already validated by checkTick), evicting the
    // oldest snapshot when full and every snapshot half a tick range or more behind `tick`.
    void commitSpare(uint32_t tick) noexcept {
        slots_[(head_ + size_) % slots_.size()].tick = tick;
        if (size_ == capacity_) {
            head_ = (head_ + 1) % slots_.size();
        } else {
            ++size_;
        }
        while (size_ > 1 && !isTickNewer(tick, at(0).tick)) {
            head_ = (head_ + 1) % slots_.size();
            --size_;
        }
    }

    size_t capacity_ = kDefaultCapacity;
    std::vector<Slot> slots_;
    size_t head_ = 0;
    size_t size_ = 0;
    std::unordered_map<uint32_t, uint32_t> acked_;
    std::vector<uint32_t> removedScratch_; // baseline positions removed by the packet being decoded
};

struct SnapshotPacketInfo {
    bool hasBaseline = false;
    uint32_t baselineTick = 0;
    uint32_t tick = 0;
    uint64_t entityCount = 0;  // entities in the decoded snapshot
    uint64_t removedCount = 0; // baseline entities absent from the snapshot
    uint64_t spawnedCount = 0; // entities sent in full (all of them without a baseline)
};

namespace detail {

// Elias gamma code of v + 1 (see the packet layout above). v must be below UINT64_MAX.
inline void writeSnapshotGamma(BitWriter& w, uint64_t v) {
    const uint64_t x = v + 1U;
    const auto n = static_cast<uint32_t>(std::bit_width(x)); // 1..64
    w.writeBitsFast(1ULL << (n - 1U), n);                     // n-1 zeros, then a one
    w.writeBitsFast(x, n - 1U);                               // low bits; the top bit is implied
}

[[nodiscard]] inline bool readSnapshotGamma(BitReader& r, uint64_t& out) noexcept {
    uint32_t zeros = 0;
    for (;;) {
        bool bit = false;
        if (!r.tryReadBit(bit)) return false;
        if (bit) break;
        if (++zeros > 63U) return false;
    }
    uint64_t low = 0;
    if (!r.tryReadBits(zeros, low)) return false;
    out = ((1ULL << zeros) | low) - 1U;
    return true;
}

template <typename T>
[[nodiscard]] const T& defaultSnapshotValue() {
    static const T value{};
    return value;
}

struct SnapshotDecoder {
    // Decodes one packet into history.spare() without changing what the history exposes.
    template <HasTypeSchema T>
    [[nodiscard]] static Status decode(
        BitReader& reader,
        SnapshotHistory<T>& history,
        const DeltaOptions& opts,
        SnapshotPacketInfo& info) {
        CYKIVE_TRACE_SCOPE("CyKive.Snapshot.Decode");
        const auto eof = [] {
            return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF in snapshot packet");
        };
        uint64_t bits = 0;
        if (!reader.tryReadBit(info.hasBaseline)) return eof();
        if (info.hasBaseline) {
            if (!reader.tryReadBits(32, bits)) return eof();
            info.baselineTick = static_cast<uint32_t>(bits);
        }
        if (!reader.tryReadBits(32, bits)) return eof();
        info.tick = static_cast<uint32_t>(bits);

        Status st = DeltaCodec::readDeltaHeader<T>(reader);
        if (!st) return st;

        if (const auto latest = history.latestTick(); latest && !isTickNewer(info.tick, *latest)) {
            return Status::error(ErrorCode::InvalidArgument, "Stale or duplicate snapshot tick");
        }
        if (info.hasBaseline && !isTickNewer(info.tick, info.baselineTick)) {
            return Status::error(ErrorCode::InvalidFormat, "Snapshot baseline tick is not older than its tick");
        }

        const Snapshot<T>* base = nullptr;
        if (info.hasBaseline) {
            base = history.find(info.baselineTick);
            if (base == nullptr) {
                return Status::error(ErrorCode::DeltaIncompatible, "Snapshot baseline tick is unknown or was evicted");
            }
        }
        const uint64_t baseSize = base != nullptr ? static_cast<uint64_t>(base->size()) : 0U;

        // Removed baseline positions. Every gap costs at least one bit: reject impossible
        // counts before touching the scratch buffer.
        std::vector<uint32_t>& removed = history.removedScratch_;
        removed.clear();
        info.removedCount = 0;
        if (info.hasBaseline) {
            if (!readSnapshotGamma(reader, info.removedCount)) return eof();
            if (info.removedCount > baseSize) {
                return Status::error(ErrorCode::InvalidFormat, "Snapshot removes more entities than its baseline holds");
            }
            if (info.removedCount > static_cast<uint64_t>(reader.bitsRemaining())) {
                return Status::error(ErrorCode::LimitExceeded, "Snapshot removed count exceeds packet size");
            }
            st = reader.budget().tryReserve(info.removedCount * sizeof(uint32_t));
            if (!st) return st;
            removed.reserve(static_cast<size_t>(info.removedCount));
            uint64_t next = 0;
            for (uint64_t i = 0; i < info.removedCount; ++i) {
                uint64_t gap = 0;
                if (!readSnapshotGamma(reader, gap)) return eof();
                if (gap >= baseSize - next) {
                    return Status::error(ErrorCode::InvalidFormat, "Snapshot removed position is out of range");
                }
                const uint64_t pos = next + gap;
                removed.push_back(static_cast<uint32_t>(pos));
                next = pos + 1U;
            }
        }

        if (!readSnapshotGamma(reader, info.spawnedCount)) return eof();
        const uint64_t kept = baseSize - info.removedCount;
        // A spawned entity costs at least 2 bits (id gap + body), a kept one at least 1 bit.
        const uint64_t remainingBits = static_cast<uint64_t>(reader.bitsRemaining());
        if (info.spawnedCount > opts.limits.maxSequenceElements ||
            info.spawnedCount > remainingBits / 2U ||
            kept > remainingBits - info.spawnedCount * 2U) {
            return Status::error(ErrorCode::LimitExceeded, "Snapshot entity count exceeds limits or packet size");
        }
        info.entityCount = kept + info.spawnedCount;
        if (info.entityCount > opts.limits.maxSequenceElements) {
            return Status::error(ErrorCode::LimitExceeded, "Snapshot entity count exceeds ReadLimits::maxSequenceElements");
        }
        uint64_t bytes = 0;
        if (!AllocationBudget::multiplyChecked(info.entityCount, sizeof(SnapshotEntity<T>), bytes)) {
            return Status::error(ErrorCode::LimitExceeded, "Snapshot allocation overflow");
        }
        st = reader.budget().tryReserve(bytes);
        if (!st) return st;

        Snapshot<T>& out = history.spare(); // never aliases `base`
        out.resize(static_cast<size_t>(info.entityCount));
        const T& fallback = defaultSnapshotValue<T>();
        uint64_t spawnedLeft = info.spawnedCount;
        uint64_t keptLeft = kept;
        size_t basePos = 0;
        size_t removedPos = 0;
        uint64_t minId = 0; // previous id + 1
        for (SnapshotEntity<T>& entity : out) {
            bool isNew = spawnedLeft != 0;
            if (spawnedLeft != 0 && keptLeft != 0 && !reader.tryReadBit(isNew)) return eof();
            if (isNew) {
                --spawnedLeft;
                uint64_t gap = 0;
                if (!readSnapshotGamma(reader, gap)) return eof();
                if (gap > 0xFFFFFFFFULL || minId + gap > 0xFFFFFFFFULL) {
                    return Status::error(ErrorCode::InvalidFormat, "Snapshot entity id out of range");
                }
                entity.id = static_cast<uint32_t>(minId + gap);
                entity.state = fallback;
            } else {
                --keptLeft;
                while (removedPos < removed.size() && removed[removedPos] == basePos) {
                    ++removedPos;
                    ++basePos;
                }
                const SnapshotEntity<T>& from = (*base)[basePos++];
                if (from.id < minId) {
                    return Status::error(ErrorCode::InvalidFormat, "Snapshot entity ids are not strictly increasing");
                }
                entity.id = from.id;
                entity.state = from.state;
            }
            st = DeltaCodec::applyDeltaBody(entity.state, reader, opts);
            if (!st) {
                prependStatusPathIndex(st, entity.id);
                return st;
            }
            minId = static_cast<uint64_t>(entity.id) + 1U;
        }
        return Status::ok();
    }

    template <HasTypeSchema T>
    static void commit(SnapshotHistory<T>& history, uint32_t tick) noexcept {
        history.commitSpare(tick);
    }
};

} // namespace detail

// Writes one snapshot packet for `tick`. With `baseline` (the snapshot the receiver stored for
// `baselineTick`) entities are matched by id: removed ids are listed, kept entities are sent
// as deltas and spawned ones in full. Without a baseline every entity is sent in full (delta
// against T{}). Both snapshots must have strictly increasing ids, and `baselineTick` must be
// older than `tick`, otherwise InvalidArgument. On error the writer is restored to its
// previous length; an entity error carries the entity id as path index.
template <HasTypeSchema T>
[[nodiscard]] Status encodeSnapshot(
    uint32_t tick,
    const Snapshot<T>& current,
    const std::type_identity_t<Snapshot<T>>* baseline, // non-deduced: nullptr is accepted
    uint32_t baselineTick,
    BitWriter& writer,
    const DeltaOptions& opts = {}) {
    CYKIVE_TRACE_SCOPE("CyKive.Snapshot.Encode");
    if (baseline != nullptr && !isTickNewer(tick, baselineTick)) {
        return Status::error(ErrorCode::InvalidArgument, "Snapshot baseline tick must be older than the snapshot tick");
    }
    if (!hasAscendingIds(current) || (baseline != nullptr && !hasAscendingIds(*baseline))) {
        return Status::error(ErrorCode::InvalidArgument, "Snapshot entity ids must be strictly increasing");
    }
    static const Snapshot<T> kEmpty;
    const Snapshot<T>& base = baseline != nullptr ? *baseline : kEmpty;

    // Pass 1: count removed (baseline only) and spawned (current only) entities.
    uint64_t removedCount = 0;
    uint64_t spawnedCount = 0;
    {
        size_t b = 0;
        for (const SnapshotEntity<T>& e : current) {
            while (b < base.size() && base[b].id < e.id) {
                ++removedCount;
                ++b;
            }
            if (b < base.size() && base[b].id == e.id) {
                ++b;
            } else {
                ++spawnedCount;
            }
        }
        removedCount += static_cast<uint64_t>(base.size() - b);
    }

    const size_t mark = writer.bitLength();
    writer.writeBit(baseline != nullptr);
    if (baseline != nullptr) {
        writer.writeBitsFast(baselineTick, 32);
    }
    writer.writeBitsFast(tick, 32);
    DeltaCodec::writeDeltaHeader<T>(writer);

    // Pass 2: removed baseline positions, delta-coded.
    if (baseline != nullptr) {
        detail::writeSnapshotGamma(writer, removedCount);
        size_t c = 0;
        size_t next = 0;
        for (size_t b = 0; b < base.size(); ++b) {
            while (c < current.size() && current[c].id < base[b].id) ++c;
            if (c < current.size() && current[c].id == base[b].id) continue;
            detail::writeSnapshotGamma(writer, static_cast<uint64_t>(b - next));
            next = b + 1;
        }
    }

    // Pass 3: entities in id order.
    detail::writeSnapshotGamma(writer, spawnedCount);
    const T& fallback = detail::defaultSnapshotValue<T>();
    uint64_t spawnedLeft = spawnedCount;
    uint64_t keptLeft = static_cast<uint64_t>(current.size()) - spawnedCount;
    uint64_t minId = 0;
    size_t b = 0;
    for (const SnapshotEntity<T>& e : current) {
        while (b < base.size() && base[b].id < e.id) ++b;
        const bool isNew = !(b < base.size() && base[b].id == e.id);
        if (spawnedLeft != 0 && keptLeft != 0) {
            writer.writeBit(isNew);
        }
        Status st = Status::ok();
        if (isNew) {
            --spawnedLeft;
            detail::writeSnapshotGamma(writer, static_cast<uint64_t>(e.id) - minId);
            st = DeltaCodec::writeDeltaBody(fallback, e.state, writer, opts);
        } else {
            --keptLeft;
            st = DeltaCodec::writeDeltaBody(base[b].state, e.state, writer, opts);
            ++b;
        }
        if (!st) {
            writer.truncateBits(mark);
            prependStatusPathIndex(st, e.id);
            return st;
        }
        minId = static_cast<uint64_t>(e.id) + 1U;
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
    const std::type_identity_t<Snapshot<T>>& current,
    BitWriter& writer,
    const DeltaOptions& opts = {}) {
    const std::optional<uint32_t> baseTick = history.baselineTick(clientId);
    const Snapshot<T>* baseline = baseTick ? history.find(*baseTick) : nullptr;
    return encodeSnapshot<T>(tick, current, baseline, baseTick.value_or(0U), writer, opts);
}

// Reads one snapshot packet and stores the decoded snapshot in `history` under its tick.
// Errors (history left unchanged):
//   DeltaIncompatible  baseline tick not in `history`, or TypeId/SchemaVersion fingerprint
//                      mismatch (also when a kept entity's delta does not fit its baseline);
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
    Status st = detail::SnapshotDecoder::decode(reader, history, opts, info);
    if (!st) return st;
    detail::SnapshotDecoder::commit(history, info.tick);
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
    Status st = detail::SnapshotDecoder::decode(reader, history, opts, info);
    if (!st) return st;
    if (!reader.atPaddedEnd()) {
        return Status::error(ErrorCode::InvalidFormat, "Trailing data after snapshot packet");
    }
    detail::SnapshotDecoder::commit(history, info.tick);
    if (outInfo != nullptr) *outInfo = info;
    return Status::ok();
}

} // namespace cykive::net
