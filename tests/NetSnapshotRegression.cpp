// Netcode snapshot helper regression: SnapshotHistory ring, per-client baselines, id-based
// baseline-relative snapshot packets, tick wraparound and allocation-free steady-state decode,
// including a lossy, reordering, delayed-ack link with entities spawning and despawning.
#include "cykive/CyKive.h"
#include "cykive/net/SnapshotHistory.h"
#include "TestHarness.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <iterator>
#include <map>
#include <new>
#include <span>
#include <string>
#include <vector>

namespace {
std::atomic<uint64_t> g_allocations{0};

// MSVC debug iterators allocate a "container proxy" for every std container, so the exact
// zero-allocation checks are only meaningful when iterator debugging is off.
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL > 0
constexpr bool kExactBudgets = false;
#else
constexpr bool kExactBudgets = true;
#endif
} // namespace

// GCC cannot see that the replaced operator new below returns malloc() memory.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

void* operator new(std::size_t size) {
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(size == 0 ? 1 : size)) {
        return p;
    }
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}

namespace {

using namespace cykive;
using net::SnapshotHistory;

struct NsVec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct NsEntity {
    NsVec2 pos;
    NsVec2 vel;
    int32_t health = 100;
    uint8_t team = 0;
    bool alive = true;
    std::string anim = "idle";
};

struct NsOther {
    uint32_t value = 0;
};

} // namespace

namespace cykive {
template <>
struct TypeSchema<NsVec2> {
    static constexpr std::string_view kTypeName = "ns.Vec2";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("x", &NsVec2::x);
        s.template field<2>("y", &NsVec2::y);
    }
};
template <>
struct TypeSchema<NsEntity> {
    static constexpr std::string_view kTypeName = "ns.Entity";
    static constexpr SchemaVersion kVersion = 2;
    static void describe(auto& s) {
        s.template field<2>("pos", &NsEntity::pos);
        s.template field<3>("vel", &NsEntity::vel);
        s.template field<4>("health", &NsEntity::health);
        s.template field<5>("team", &NsEntity::team);
        s.template field<6>("alive", &NsEntity::alive);
        s.template field<7>("anim", &NsEntity::anim);
    }
};
template <>
struct TypeSchema<NsOther> {
    static constexpr std::string_view kTypeName = "ns.Other";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("value", &NsOther::value); }
};
} // namespace cykive

namespace {

using World = net::Snapshot<NsEntity>;
using net::isTickNewer;

struct Rng {
    uint32_t state;
    uint32_t next() {
        state = state * 1664525U + 1013904223U;
        return state >> 8U;
    }
    bool chance(uint32_t percent) { return next() % 100U < percent; }
};

NsEntity makeEntity(uint32_t id) {
    NsEntity e;
    e.pos = NsVec2{static_cast<float>(id) * 3.0f, 1.0f};
    e.team = static_cast<uint8_t>(id % 2U);
    return e;
}

// Entities with ids firstId, firstId + 1, ...
World makeWorld(size_t n, uint32_t firstId = 1) {
    World w(n);
    for (size_t i = 0; i < n; ++i) {
        w[i].id = firstId + static_cast<uint32_t>(i);
        w[i].state = makeEntity(w[i].id);
    }
    return w;
}

void stepWorld(World& w, Rng& rng) {
    for (auto& entity : w) {
        NsEntity& e = entity.state;
        if (rng.chance(30)) {
            e.vel.x = static_cast<float>(static_cast<int32_t>(rng.next() % 9U) - 4) * 0.5f;
        }
        e.pos.x += e.vel.x;
        e.pos.y += e.vel.y;
        if (rng.chance(5)) {
            e.health -= 7;
            e.alive = e.health > 0;
            e.anim = e.alive ? "hit" : "dead";
        } else if (rng.chance(5)) {
            e.anim = "idle";
        }
    }
}

bool sameWorld(const World& a, const World& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].id != b[i].id || !DeltaCodec::equals(a[i].state, b[i].state)) return false;
    }
    return true;
}

// Packet writer helpers for forged packets (same gamma code as the library).
void putGamma(BitWriter& w, uint64_t v) {
    uint64_t x = v + 1U;
    uint32_t n = 0;
    for (uint64_t t = x; t != 0; t >>= 1U) ++n;
    for (uint32_t i = 1; i < n; ++i) w.writeBit(false);
    w.writeBit(true);
    w.writeBitsFast(x, n - 1U);
}

void putHeader(BitWriter& w, bool hasBaseline, uint32_t baselineTick, uint32_t tick) {
    w.writeBit(hasBaseline);
    if (hasBaseline) w.writeBitsFast(baselineTick, 32);
    w.writeBitsFast(tick, 32);
    DeltaCodec::writeDeltaHeader<NsEntity>(w);
}

// ---- Ring buffer & baselines -------------------------------------------------------------
void testHistoryBasics(test::TestContext& ctx) {
    SnapshotHistory<NsEntity> h(4);
    CYKIVE_CHECK_EQ(ctx, h.capacity(), size_t(4));
    CYKIVE_CHECK(ctx, h.empty());
    CYKIVE_CHECK(ctx, h.latest() == nullptr);
    CYKIVE_CHECK(ctx, !h.latestTick().has_value());

    for (uint32_t t = 1; t <= 10; ++t) {
        CYKIVE_CHECK(ctx, h.push(t, makeWorld(t)).isOk());
    }
    CYKIVE_CHECK_EQ(ctx, h.size(), size_t(4));
    CYKIVE_CHECK_EQ(ctx, h.oldestTick().value_or(0), uint32_t(7));
    CYKIVE_CHECK_EQ(ctx, h.latestTick().value_or(0), uint32_t(10));
    CYKIVE_CHECK(ctx, h.latest() != nullptr && h.latest()->size() == 10);
    CYKIVE_CHECK(ctx, h.find(6) == nullptr);
    for (uint32_t t = 7; t <= 10; ++t) {
        const auto* s = h.find(t);
        CYKIVE_CHECK(ctx, s != nullptr && s->size() == t);
    }
    CYKIVE_CHECK(ctx, h.find(11) == nullptr);

    // Ticks must be newer than the latest one; ids strictly increasing.
    CYKIVE_CHECK_EQ(ctx, h.push(10, makeWorld(1)).code, ErrorCode::InvalidArgument);
    CYKIVE_CHECK_EQ(ctx, h.push(3, makeWorld(1)).code, ErrorCode::InvalidArgument);
    World unsorted = makeWorld(3);
    std::swap(unsorted[0], unsorted[2]);
    CYKIVE_CHECK_EQ(ctx, h.push(11, unsorted).code, ErrorCode::InvalidArgument);
    World duplicated = makeWorld(3);
    duplicated[1].id = duplicated[0].id;
    CYKIVE_CHECK_EQ(ctx, h.push(11, duplicated).code, ErrorCode::InvalidArgument);
    CYKIVE_CHECK_EQ(ctx, h.size(), size_t(4));
    CYKIVE_CHECK(ctx, h.find(10) != nullptr && h.find(10)->size() == 10);

    // Entity lookup by id.
    const World sparseIds = World{{3, makeEntity(3)}, {70, makeEntity(70)}, {900, makeEntity(900)}};
    CYKIVE_CHECK(ctx, net::hasAscendingIds(sparseIds));
    CYKIVE_CHECK(ctx, !net::hasAscendingIds(unsorted));
    const NsEntity* found = net::findEntity(sparseIds, 70);
    CYKIVE_CHECK(ctx, found != nullptr && found->pos.x == 210.0f);
    CYKIVE_CHECK(ctx, net::findEntity(sparseIds, 71) == nullptr);
    CYKIVE_CHECK(ctx, net::findEntity(sparseIds, 1000) == nullptr);

    // Baselines: newest acknowledged tick still in the history.
    CYKIVE_CHECK(ctx, !h.baselineTick(1).has_value());
    CYKIVE_CHECK(ctx, h.acknowledge(1, 8));
    CYKIVE_CHECK_EQ(ctx, h.baselineTick(1).value_or(0), uint32_t(8));
    CYKIVE_CHECK(ctx, !h.acknowledge(1, 7));  // older ack arriving late: ignored
    CYKIVE_CHECK(ctx, !h.acknowledge(1, 8));  // duplicate
    CYKIVE_CHECK(ctx, !h.acknowledge(1, 3));  // evicted tick
    CYKIVE_CHECK(ctx, !h.acknowledge(2, 42)); // never stored
    CYKIVE_CHECK(ctx, !h.baselineTick(2).has_value());
    CYKIVE_CHECK(ctx, h.acknowledge(2, 10));
    CYKIVE_CHECK_EQ(ctx, h.baselineTick(1).value_or(0), uint32_t(8));

    // Evicting the acknowledged snapshot drops the baseline (full snapshot next time).
    CYKIVE_CHECK(ctx, h.push(11, makeWorld(1)).isOk());
    CYKIVE_CHECK(ctx, h.push(12, makeWorld(1)).isOk());
    CYKIVE_CHECK(ctx, h.find(8) == nullptr);
    CYKIVE_CHECK(ctx, !h.baselineTick(1).has_value());
    CYKIVE_CHECK_EQ(ctx, h.baselineTick(2).value_or(0), uint32_t(10));
    CYKIVE_CHECK(ctx, h.acknowledge(1, 11)); // the evicted ack is replaced by any held tick
    CYKIVE_CHECK_EQ(ctx, h.baselineTick(1).value_or(0), uint32_t(11));
    h.forgetClient(2);
    CYKIVE_CHECK(ctx, !h.baselineTick(2).has_value());

    // Sparse ticks: lookup by exact tick only.
    SnapshotHistory<NsEntity> sparse(8);
    for (uint32_t t : {100U, 105U, 230U, 231U, 4000U}) {
        CYKIVE_CHECK(ctx, sparse.push(t, makeWorld(2)).isOk());
    }
    CYKIVE_CHECK(ctx, sparse.find(105) != nullptr);
    CYKIVE_CHECK(ctx, sparse.find(104) == nullptr);
    CYKIVE_CHECK(ctx, sparse.find(4000) != nullptr);
    CYKIVE_CHECK(ctx, sparse.find(99) == nullptr);

    // Capacity 0 is treated as 1.
    SnapshotHistory<NsEntity> one(0);
    CYKIVE_CHECK_EQ(ctx, one.capacity(), size_t(1));
    CYKIVE_CHECK(ctx, one.push(1, makeWorld(1)).isOk());
    CYKIVE_CHECK(ctx, one.push(2, makeWorld(2)).isOk());
    CYKIVE_CHECK(ctx, one.find(1) == nullptr && one.find(2) != nullptr);
    one.clear();
    CYKIVE_CHECK(ctx, one.empty());
    CYKIVE_CHECK(ctx, one.push(1, makeWorld(1)).isOk()); // ticks restart after clear()
}

// ---- Tick wraparound (serial-number arithmetic) -------------------------------------------
void testTickWraparound(test::TestContext& ctx) {
    CYKIVE_CHECK(ctx, isTickNewer(1, 0));
    CYKIVE_CHECK(ctx, !isTickNewer(0, 1));
    CYKIVE_CHECK(ctx, !isTickNewer(5, 5));
    CYKIVE_CHECK(ctx, isTickNewer(0, 0xFFFFFFFFU));
    CYKIVE_CHECK(ctx, isTickNewer(0x10U, 0xFFFFFF00U));
    CYKIVE_CHECK(ctx, !isTickNewer(0xFFFFFF00U, 0x10U));
    CYKIVE_CHECK(ctx, isTickNewer(0x7FFFFFFFU, 0));
    CYKIVE_CHECK(ctx, !isTickNewer(0x80000000U, 0)); // exactly half a range: ambiguous, not newer

    SnapshotHistory<NsEntity> h(8);
    const uint32_t start = 0xFFFFFFFCU;
    for (uint32_t i = 0; i < 12; ++i) {
        CYKIVE_CHECK(ctx, h.push(start + i, makeWorld(i + 1)).isOk());
    }
    // Holds start+4 .. start+11 = 0 .. 7.
    CYKIVE_CHECK_EQ(ctx, h.size(), size_t(8));
    CYKIVE_CHECK_EQ(ctx, h.oldestTick().value_or(99), uint32_t(0));
    CYKIVE_CHECK_EQ(ctx, h.latestTick().value_or(99), uint32_t(7));
    CYKIVE_CHECK(ctx, h.find(0xFFFFFFFFU) == nullptr);
    CYKIVE_CHECK(ctx, h.find(3) != nullptr && h.find(3)->size() == 8);

    SnapshotHistory<NsEntity> w(8);
    for (uint32_t t : {0xFFFFFFFAU, 0xFFFFFFFEU, 0xFFFFFFFFU, 0U, 2U, 9U}) {
        CYKIVE_CHECK(ctx, w.push(t, makeWorld(2)).isOk());
    }
    CYKIVE_CHECK_EQ(ctx, w.size(), size_t(6));
    for (uint32_t t : {0xFFFFFFFAU, 0xFFFFFFFEU, 0xFFFFFFFFU, 0U, 2U, 9U}) {
        CYKIVE_CHECK(ctx, w.find(t) != nullptr);
    }
    for (uint32_t t : {0xFFFFFFFBU, 0xFFFFFFFDU, 1U, 3U, 8U, 10U, 0x7FFFFFFFU}) {
        CYKIVE_CHECK(ctx, w.find(t) == nullptr);
    }
    CYKIVE_CHECK_EQ(ctx, w.push(0xFFFFFFF0U, makeWorld(1)).code, ErrorCode::InvalidArgument); // before the wrap
    CYKIVE_CHECK_EQ(ctx, w.push(9U, makeWorld(1)).code, ErrorCode::InvalidArgument);

    // Acknowledgements across the wrap.
    CYKIVE_CHECK(ctx, w.acknowledge(1, 0xFFFFFFFEU));
    CYKIVE_CHECK(ctx, w.acknowledge(1, 2U));
    CYKIVE_CHECK(ctx, !w.acknowledge(1, 0xFFFFFFFFU)); // older than 2 across the wrap
    CYKIVE_CHECK_EQ(ctx, w.baselineTick(1).value_or(99), uint32_t(2));

    // Entries half a range behind the newest tick are dropped.
    SnapshotHistory<NsEntity> far(8);
    CYKIVE_CHECK(ctx, far.push(10U, makeWorld(1)).isOk());
    CYKIVE_CHECK(ctx, far.push(10U + 0x7FFFFFFFU, makeWorld(1)).isOk());
    CYKIVE_CHECK_EQ(ctx, far.size(), size_t(2));
    CYKIVE_CHECK(ctx, far.push(10U + 0x80000000U, makeWorld(1)).isOk());
    CYKIVE_CHECK_EQ(ctx, far.size(), size_t(2));
    CYKIVE_CHECK_EQ(ctx, far.oldestTick().value_or(0), 10U + 0x7FFFFFFFU);
    CYKIVE_CHECK(ctx, far.find(10U) == nullptr);

    // Packets across the wrap.
    SnapshotHistory<NsEntity> client(4);
    World w1 = makeWorld(5);
    World w2 = w1;
    w2[2].state.health = 3;
    BitWriter full;
    CYKIVE_CHECK(ctx, net::encodeSnapshot(0xFFFFFFFFU, w1, nullptr, 0, full).isOk());
    CYKIVE_CHECK(ctx, net::decodeSnapshotBytes(full.buffer(), client).isOk());
    BitWriter delta;
    CYKIVE_CHECK(ctx, net::encodeSnapshot(1U, w2, &w1, 0xFFFFFFFFU, delta).isOk());
    net::SnapshotPacketInfo info;
    CYKIVE_CHECK(ctx, net::decodeSnapshotBytes(delta.buffer(), client, {}, &info).isOk());
    CYKIVE_CHECK(ctx, info.hasBaseline && info.baselineTick == 0xFFFFFFFFU && info.tick == 1U);
    CYKIVE_CHECK(ctx, sameWorld(*client.latest(), w2));
    // Baseline "newer" than the tick across the wrap is rejected on both sides.
    BitWriter bad;
    CYKIVE_CHECK_EQ(ctx, net::encodeSnapshot(0xFFFFFFFFU, w2, &w1, 1U, bad).code, ErrorCode::InvalidArgument);
    CYKIVE_CHECK_EQ(ctx, bad.bitLength(), size_t(0));
}

// ---- Packet encode / decode ---------------------------------------------------------------
void testPacketRoundTrip(test::TestContext& ctx) {
    SnapshotHistory<NsEntity> server(16);
    SnapshotHistory<NsEntity> client(16);
    World w1 = makeWorld(20);
    World w2 = w1;
    w2[3].state.pos.x += 1.0f;
    w2[7].state.anim = "run";

    BitWriter full;
    CYKIVE_CHECK(ctx, net::encodeSnapshot(1, w1, nullptr, 0, full).isOk());
    net::SnapshotPacketInfo info;
    CYKIVE_CHECK(ctx, net::decodeSnapshotBytes(full.buffer(), client, {}, &info).isOk());
    CYKIVE_CHECK(ctx, !info.hasBaseline && info.tick == 1 && info.entityCount == 20 && info.spawnedCount == 20);
    CYKIVE_CHECK(ctx, client.find(1) != nullptr && sameWorld(*client.find(1), w1));

    BitWriter delta;
    CYKIVE_CHECK(ctx, net::encodeSnapshot(2, w2, &w1, 1, delta).isOk());
    CYKIVE_CHECK(ctx, delta.byteLength() < full.byteLength() / 4U);
    CYKIVE_CHECK(ctx, net::decodeSnapshotBytes(delta.buffer(), client, {}, &info).isOk());
    CYKIVE_CHECK(ctx, info.hasBaseline && info.baselineTick == 1 && info.tick == 2);
    CYKIVE_CHECK(ctx, info.removedCount == 0 && info.spawnedCount == 0 && info.entityCount == 20);
    CYKIVE_CHECK(ctx, client.latest() != nullptr && sameWorld(*client.latest(), w2));

    // Unchanged world against a baseline: header + 2 count bits + 1 bit per entity.
    BitWriter idle;
    CYKIVE_CHECK(ctx, net::encodeSnapshot(3, w2, &w2, 2, idle).isOk());
    CYKIVE_CHECK_EQ(ctx, idle.bitLength(), size_t(1U + 32U + 32U + 32U + 1U + 1U + 20U));

    // Spawn (id 99) and despawn (id 5) stay a delta against the baseline.
    World w4 = w2;
    w4.erase(w4.begin() + 4); // id 5
    w4.push_back({99, makeEntity(99)});
    w4.back().state.anim = "spawned";
    BitWriter churn;
    CYKIVE_CHECK(ctx, net::encodeSnapshot(4, w4, &w2, 2, churn).isOk());
    CYKIVE_CHECK(ctx, net::decodeSnapshotBytes(churn.buffer(), client, {}, &info).isOk());
    CYKIVE_CHECK(ctx, info.hasBaseline && info.entityCount == 20 && info.removedCount == 1 && info.spawnedCount == 1);
    CYKIVE_CHECK(ctx, sameWorld(*client.latest(), w4));
    CYKIVE_CHECK(ctx, churn.bitLength() < full.bitLength() / 3U);
    std::cout << "[NetSnapshot] 20 entities: full=" << full.bitLength() << "b idle=" << idle.bitLength()
              << "b spawn+despawn=" << churn.bitLength() << "b\n";

    // Everything replaced, interleaved spawns, sparse and extreme ids.
    World w5 = World{{0, makeEntity(0)}, {6, makeEntity(6)}, {50, makeEntity(50)},
                     {99, w4.back().state}, {123456789U, makeEntity(7)}, {0xFFFFFFFFU, makeEntity(8)}};
    BitWriter mixed;
    CYKIVE_CHECK(ctx, net::encodeSnapshot(5, w5, &w4, 4, mixed).isOk());
    CYKIVE_CHECK(ctx, net::decodeSnapshotBytes(mixed.buffer(), client, {}, &info).isOk());
    CYKIVE_CHECK(ctx, info.removedCount == 18 && info.spawnedCount == 4 && info.entityCount == 6);
    CYKIVE_CHECK(ctx, sameWorld(*client.latest(), w5));
    // Everything removed.
    BitWriter none;
    CYKIVE_CHECK(ctx, net::encodeSnapshot(6, World{}, &w5, 5, none).isOk());
    CYKIVE_CHECK(ctx, net::decodeSnapshotBytes(none.buffer(), client, {}, &info).isOk());
    CYKIVE_CHECK(ctx, client.latest()->empty() && info.removedCount == 6);
    // Full snapshot with extreme ids.
    BitWriter fullSparse;
    CYKIVE_CHECK(ctx, net::encodeSnapshot(7, w5, nullptr, 0, fullSparse).isOk());
    CYKIVE_CHECK(ctx, net::decodeSnapshotBytes(fullSparse.buffer(), client).isOk());
    CYKIVE_CHECK(ctx, sameWorld(*client.latest(), w5));

    // Invalid inputs on the encoder side; the writer is left untouched.
    BitWriter bad;
    bad.writeBit(true);
    CYKIVE_CHECK_EQ(ctx, net::encodeSnapshot(5, w4, &w4, 5, bad).code, ErrorCode::InvalidArgument);
    World unsorted = w4;
    std::swap(unsorted[1], unsorted[2]);
    CYKIVE_CHECK_EQ(ctx, net::encodeSnapshot(9, unsorted, nullptr, 0, bad).code, ErrorCode::InvalidArgument);
    CYKIVE_CHECK_EQ(ctx, net::encodeSnapshot(9, w4, &unsorted, 8, bad).code, ErrorCode::InvalidArgument);
    CYKIVE_CHECK_EQ(ctx, bad.bitLength(), size_t(1));

    // Server-side convenience picks the acknowledged baseline.
    CYKIVE_CHECK(ctx, server.push(1, w1).isOk());
    CYKIVE_CHECK(ctx, server.push(2, w2).isOk());
    BitWriter p;
    CYKIVE_CHECK(ctx, net::encodeSnapshotForClient(server, 7, 2, w2, p).isOk());
    CYKIVE_CHECK(ctx, (p.buffer()[0] & 1U) == 0U); // no ack yet: full snapshot
    CYKIVE_CHECK(ctx, server.acknowledge(7, 1));
    p.reset();
    CYKIVE_CHECK(ctx, net::encodeSnapshotForClient(server, 7, 2, w2, p).isOk());
    CYKIVE_CHECK(ctx, (p.buffer()[0] & 1U) == 1U);
}

void testRejections(test::TestContext& ctx) {
    const World w1 = makeWorld(10);
    World w2 = w1;
    w2[0].state.health = 1;

    BitWriter delta;
    CYKIVE_CHECK(ctx, net::encodeSnapshot(2, w2, &w1, 1, delta).isOk());

    // Unknown baseline: the client never received tick 1.
    {
        SnapshotHistory<NsEntity> client(8);
        CYKIVE_CHECK_EQ(ctx, net::decodeSnapshotBytes(delta.buffer(), client).code, ErrorCode::DeltaIncompatible);
        CYKIVE_CHECK(ctx, client.empty());
    }
    // Baseline evicted on the client.
    {
        BitWriter late;
        CYKIVE_CHECK(ctx, net::encodeSnapshot(5, w2, &w1, 1, late).isOk());
        SnapshotHistory<NsEntity> client(2);
        CYKIVE_CHECK(ctx, client.push(1, w1).isOk());
        CYKIVE_CHECK(ctx, client.push(3, w1).isOk());
        CYKIVE_CHECK(ctx, client.push(4, w1).isOk());
        CYKIVE_CHECK(ctx, client.find(1) == nullptr);
        CYKIVE_CHECK_EQ(ctx, net::decodeSnapshotBytes(late.buffer(), client).code, ErrorCode::DeltaIncompatible);
        CYKIVE_CHECK_EQ(ctx, client.latestTick().value_or(0), uint32_t(4));
        // Same packet with the baseline still present decodes.
        SnapshotHistory<NsEntity> fresh(2);
        CYKIVE_CHECK(ctx, fresh.push(1, w1).isOk());
        CYKIVE_CHECK(ctx, net::decodeSnapshotBytes(late.buffer(), fresh).isOk());
        CYKIVE_CHECK(ctx, sameWorld(*fresh.latest(), w2));
    }
    // Stale / duplicate packet.
    {
        SnapshotHistory<NsEntity> client(8);
        CYKIVE_CHECK(ctx, client.push(1, w1).isOk());
        CYKIVE_CHECK(ctx, net::decodeSnapshotBytes(delta.buffer(), client).isOk());
        CYKIVE_CHECK_EQ(ctx, net::decodeSnapshotBytes(delta.buffer(), client).code, ErrorCode::InvalidArgument);
        CYKIVE_CHECK_EQ(ctx, client.size(), size_t(2));
        CYKIVE_CHECK(ctx, sameWorld(*client.latest(), w2));
    }
    // Wrong entity type.
    {
        SnapshotHistory<NsOther> other(8);
        BitWriter full;
        CYKIVE_CHECK(ctx, net::encodeSnapshot(1, w1, nullptr, 0, full).isOk());
        CYKIVE_CHECK_EQ(ctx, net::decodeSnapshotBytes(full.buffer(), other).code, ErrorCode::DeltaIncompatible);
    }
    // Truncated packets (full and churning delta) never modify the history, even when the
    // failure happens after entities were partially applied and the ring is full.
    {
        World big = makeWorld(32);
        for (auto& e : big) e.state.anim = "a_rather_long_animation_name_" + std::to_string(e.id);
        World next = big;
        next.erase(next.begin() + 3, next.begin() + 6);
        next.push_back({500, makeEntity(500)});
        next.push_back({501, makeEntity(501)});
        for (auto& e : next) e.state.pos.y += 2.0f;
        BitWriter full;
        BitWriter churn;
        CYKIVE_CHECK(ctx, net::encodeSnapshot(1, big, nullptr, 0, full).isOk());
        CYKIVE_CHECK(ctx, net::encodeSnapshot(3, next, &big, 1, churn).isOk());
        bool allFailed = true;
        for (size_t len = 0; len + 1 < full.buffer().size(); len += 3) {
            SnapshotHistory<NsEntity> client(4);
            Status st = net::decodeSnapshotBytes(std::span<const uint8_t>(full.buffer().data(), len), client);
            allFailed = allFailed && !st.isOk() && client.empty();
        }
        CYKIVE_CHECK(ctx, allFailed);

        SnapshotHistory<NsEntity> client(2);
        CYKIVE_CHECK(ctx, client.push(1, big).isOk());
        CYKIVE_CHECK(ctx, client.push(2, makeWorld(3)).isOk()); // full: baseline 1 is the slot to evict
        bool unchanged = true;
        for (size_t len = 0; len + 1 < churn.buffer().size(); ++len) {
            Status st = net::decodeSnapshotBytes(std::span<const uint8_t>(churn.buffer().data(), len), client);
            unchanged = unchanged && !st.isOk() && client.size() == 2 && client.find(1) != nullptr &&
                        sameWorld(*client.find(1), big) && sameWorld(*client.latest(), makeWorld(3));
        }
        CYKIVE_CHECK(ctx, unchanged);
        CYKIVE_CHECK(ctx, net::decodeSnapshotBytes(churn.buffer(), client).isOk());
        CYKIVE_CHECK(ctx, sameWorld(*client.latest(), next) && client.find(1) == nullptr);
    }
    // Trailing data after the packet.
    {
        BitWriter full;
        CYKIVE_CHECK(ctx, net::encodeSnapshot(1, w1, nullptr, 0, full).isOk());
        std::vector<uint8_t> bytes = full.buffer();
        bytes.push_back(0xAB);
        SnapshotHistory<NsEntity> client(4);
        CYKIVE_CHECK_EQ(ctx, net::decodeSnapshotBytes(bytes, client).code, ErrorCode::InvalidFormat);
        CYKIVE_CHECK(ctx, client.empty());
        // The streaming variant leaves trailing data to the caller.
        BitReader reader(bytes);
        CYKIVE_CHECK(ctx, net::decodeSnapshot(reader, client).isOk());
        CYKIVE_CHECK(ctx, !reader.atPaddedEnd());
        CYKIVE_CHECK(ctx, sameWorld(*client.latest(), w1));
    }
    // Hostile spawned count: rejected before allocating.
    for (uint64_t count : {1'000'000'000ULL, 9ULL}) {
        BitWriter forged;
        putHeader(forged, false, 0, 1);
        putGamma(forged, count);
        for (int i = 0; i < 16; ++i) forged.writeBit(false);
        SnapshotHistory<NsEntity> client(4);
        CYKIVE_CHECK_EQ(ctx, net::decodeSnapshotBytes(forged.buffer(), client).code, ErrorCode::LimitExceeded);
        CYKIVE_CHECK(ctx, client.empty());
    }
    // Entity count above ReadLimits::maxSequenceElements, and allocation budget.
    {
        BitWriter full;
        CYKIVE_CHECK(ctx, net::encodeSnapshot(1, w1, nullptr, 0, full).isOk());
        SnapshotHistory<NsEntity> client(4);
        DeltaOptions opts;
        opts.limits.maxSequenceElements = 9;
        CYKIVE_CHECK_EQ(ctx, net::decodeSnapshotBytes(full.buffer(), client, opts).code, ErrorCode::LimitExceeded);
        DeltaOptions tight;
        tight.limits.maxTotalAllocationBytes = sizeof(net::SnapshotEntity<NsEntity>) * 9U;
        CYKIVE_CHECK_EQ(ctx, net::decodeSnapshotBytes(full.buffer(), client, tight).code,
                        ErrorCode::AllocationLimitExceeded);
        CYKIVE_CHECK(ctx, client.empty());
    }
    // Forged removals: more than the baseline holds, position out of range, huge count.
    {
        SnapshotHistory<NsEntity> client(4);
        CYKIVE_CHECK(ctx, client.push(1, makeWorld(3)).isOk());
        BitWriter tooMany;
        putHeader(tooMany, true, 1, 2);
        putGamma(tooMany, 4);
        for (int i = 0; i < 4; ++i) putGamma(tooMany, 0);
        putGamma(tooMany, 0);
        CYKIVE_CHECK_EQ(ctx, net::decodeSnapshotBytes(tooMany.buffer(), client).code, ErrorCode::InvalidFormat);
        BitWriter outOfRange;
        putHeader(outOfRange, true, 1, 2);
        putGamma(outOfRange, 2);
        putGamma(outOfRange, 1); // position 1
        putGamma(outOfRange, 1); // position 3: past the 3-entity baseline
        putGamma(outOfRange, 0);
        outOfRange.writeBit(false);
        CYKIVE_CHECK_EQ(ctx, net::decodeSnapshotBytes(outOfRange.buffer(), client).code, ErrorCode::InvalidFormat);
        BitWriter hugeGap;
        putHeader(hugeGap, true, 1, 2);
        putGamma(hugeGap, 1);
        putGamma(hugeGap, 0xFFFFFFFFFFFFULL);
        putGamma(hugeGap, 0);
        CYKIVE_CHECK_EQ(ctx, net::decodeSnapshotBytes(hugeGap.buffer(), client).code, ErrorCode::InvalidFormat);
        CYKIVE_CHECK_EQ(ctx, client.size(), size_t(1));
    }
    // Forged ids: overflow past 0xFFFFFFFF, and a spawned id that breaks the ordering of the
    // kept entities that follow it.
    {
        BitWriter overflow;
        putHeader(overflow, false, 0, 1);
        putGamma(overflow, 2);
        putGamma(overflow, 0xFFFFFFFFULL); // id 0xFFFFFFFF
        overflow.writeBit(false);
        putGamma(overflow, 0); // id 0x100000000
        overflow.writeBit(false);
        SnapshotHistory<NsEntity> client(4);
        CYKIVE_CHECK_EQ(ctx, net::decodeSnapshotBytes(overflow.buffer(), client).code, ErrorCode::InvalidFormat);

        CYKIVE_CHECK(ctx, client.push(1, makeWorld(2)).isOk()); // ids 1, 2
        BitWriter order;
        putHeader(order, true, 1, 2);
        putGamma(order, 0); // nothing removed
        putGamma(order, 1); // one spawned
        order.writeBit(true);
        putGamma(order, 5); // spawned id 5
        order.writeBit(false);
        order.writeBit(false); // kept id 1 < 6
        order.writeBit(false);
        CYKIVE_CHECK_EQ(ctx, net::decodeSnapshotBytes(order.buffer(), client).code, ErrorCode::InvalidFormat);
        CYKIVE_CHECK_EQ(ctx, client.size(), size_t(1));
    }
    // Overlong gamma code (64 leading zeros).
    {
        BitWriter forged;
        putHeader(forged, false, 0, 1);
        forged.writeBitsFast(0, 64);
        forged.writeBitsFast(~0ULL, 64);
        SnapshotHistory<NsEntity> client(4);
        CYKIVE_CHECK(ctx, !net::decodeSnapshotBytes(forged.buffer(), client).isOk());
        CYKIVE_CHECK(ctx, client.empty());
    }
}

// ---- Server / client simulation -----------------------------------------------------------
struct InFlightPacket {
    uint32_t deliverAt = 0;
    uint32_t tick = 0;
    std::vector<uint8_t> bytes;
};
struct InFlightAck {
    uint32_t deliverAt = 0;
    uint32_t tick = 0;
};
struct SimClient {
    uint32_t id = 0;
    uint32_t lossPercent = 0;
    SnapshotHistory<NsEntity> history{32};
    std::deque<InFlightPacket> packets;
    std::deque<InFlightAck> acks;
    uint32_t dropped = 0, decoded = 0, stale = 0, incompatible = 0, otherErrors = 0, mismatches = 0;
    uint32_t fullPackets = 0, deltaPackets = 0;
    uint64_t fullBytes = 0, deltaBytes = 0;
    uint64_t deltaFullEquivalentBytes = 0; // size full snapshots would have had at those ticks
    uint32_t lastDecodedTick = 0;
    bool any = false;
};

// Ticks are relative to `base`, which sits just before the uint32 wrap.
void testLossySimulation(test::TestContext& ctx) {
    constexpr uint32_t kSteps = 800;
    constexpr uint32_t kBase = 0xFFFFFF00U;
    Rng rng{2024U};
    SnapshotHistory<NsEntity> server(32);
    std::map<uint32_t, World> truth;
    World world = makeWorld(24);
    uint32_t nextId = 1000;
    uint32_t spawned = 0, despawned = 0;

    std::vector<SimClient> clients(2);
    clients[0].id = 42;
    clients[0].lossPercent = 20;
    clients[1].id = 7;
    clients[1].lossPercent = 35;

    BitWriter writer;
    writer.reserveBytes(4096);
    BitWriter fullWriter;
    bool wrapped = false;

    for (uint32_t step = 1; step <= kSteps; ++step) {
        const uint32_t tick = kBase + step;
        wrapped = wrapped || tick < kBase;
        stepWorld(world, rng);
        // Spawns get fresh, increasing ids; despawns remove random entities.
        if (rng.chance(12) || world.size() < 8) {
            world.push_back({nextId, makeEntity(nextId)});
            nextId += 1U + rng.next() % 3U;
            ++spawned;
        }
        if (rng.chance(10) && world.size() > 8) {
            world.erase(world.begin() + static_cast<std::ptrdiff_t>(rng.next() % world.size()));
            ++despawned;
        }
        truth[tick] = world;
        CYKIVE_CHECK(ctx, server.push(tick, world).isOk());
        fullWriter.reset();
        CYKIVE_CHECK(ctx, net::encodeSnapshot(tick, world, nullptr, 0, fullWriter).isOk());

        for (SimClient& c : clients) {
            // Acks reaching the server this tick.
            while (!c.acks.empty() && !isTickNewer(c.acks.front().deliverAt, tick)) {
                server.acknowledge(c.id, c.acks.front().tick);
                c.acks.pop_front();
            }

            writer.reset();
            Status st = net::encodeSnapshotForClient(server, c.id, tick, world, writer);
            CYKIVE_CHECK(ctx, st.isOk());
            const bool isDelta = (writer.buffer()[0] & 1U) != 0;
            if (isDelta) {
                ++c.deltaPackets;
                c.deltaBytes += writer.byteLength();
                c.deltaFullEquivalentBytes += fullWriter.byteLength();
            } else {
                ++c.fullPackets;
                c.fullBytes += writer.byteLength();
            }

            // Link: loss, ~7% delayed by two ticks (arrives after newer packets).
            if (rng.chance(c.lossPercent)) {
                ++c.dropped;
            } else {
                const uint32_t delay = rng.chance(7) ? 2U : 0U;
                InFlightPacket pkt{tick + delay, tick, writer.buffer()};
                auto it = c.packets.end();
                while (it != c.packets.begin() && isTickNewer(std::prev(it)->deliverAt, pkt.deliverAt)) --it;
                c.packets.insert(it, std::move(pkt));
            }

            while (!c.packets.empty() && !isTickNewer(c.packets.front().deliverAt, tick)) {
                InFlightPacket pkt = std::move(c.packets.front());
                c.packets.pop_front();
                net::SnapshotPacketInfo info;
                Status dst = net::decodeSnapshotBytes(pkt.bytes, c.history, {}, &info);
                if (dst.isOk()) {
                    ++c.decoded;
                    c.any = true;
                    c.lastDecodedTick = info.tick;
                    if (!sameWorld(*c.history.latest(), truth[info.tick])) ++c.mismatches;
                    // Ack: 15% lost, 1..4 ticks late.
                    if (!rng.chance(15)) {
                        c.acks.push_back(InFlightAck{tick + 1U + rng.next() % 4U, info.tick});
                    }
                } else if (dst.code == ErrorCode::InvalidArgument && c.history.latestTick() &&
                           !isTickNewer(pkt.tick, *c.history.latestTick())) {
                    ++c.stale; // reordered packet older than what the client already has
                } else if (dst.code == ErrorCode::DeltaIncompatible) {
                    ++c.incompatible; // baseline evicted on the client: wait for a newer one
                } else {
                    ++c.otherErrors;
                    std::cerr << "unexpected decode error at tick " << pkt.tick << ": " << dst.toString() << "\n";
                }
            }
        }
    }

    CYKIVE_CHECK(ctx, wrapped);
    CYKIVE_CHECK(ctx, spawned > 50 && despawned > 50);
    for (const SimClient& c : clients) {
        std::cout << "[NetSnapshot] client " << c.id << ": sent=" << kSteps << " dropped=" << c.dropped
                  << " decoded=" << c.decoded << " stale=" << c.stale << " incompatible=" << c.incompatible
                  << " full=" << c.fullPackets << " delta=" << c.deltaPackets
                  << " avgFull=" << (c.fullPackets ? c.fullBytes / c.fullPackets : 0)
                  << " avgDelta=" << (c.deltaPackets ? c.deltaBytes / c.deltaPackets : 0)
                  << " avgFullSameTicks=" << (c.deltaPackets ? c.deltaFullEquivalentBytes / c.deltaPackets : 0)
                  << "\n";
        CYKIVE_CHECK_EQ(ctx, c.mismatches, uint32_t(0));
        CYKIVE_CHECK_EQ(ctx, c.otherErrors, uint32_t(0));
        CYKIVE_CHECK(ctx, c.dropped > 0);
        CYKIVE_CHECK(ctx, c.stale > 0);
        CYKIVE_CHECK(ctx, c.decoded > kSteps / 2U);
        CYKIVE_CHECK(ctx, c.fullPackets >= 1U);
        CYKIVE_CHECK(ctx, c.deltaPackets > c.fullPackets * 20U); // spawns/despawns stay deltas
        // Positions of moving entities change every tick and baselines are a few ticks old.
        CYKIVE_CHECK(ctx, c.deltaBytes * 10U < c.deltaFullEquivalentBytes * 6U);
        CYKIVE_CHECK(ctx, c.any && isTickNewer(c.lastDecodedTick, kBase + kSteps - 10U));
        CYKIVE_CHECK(ctx, c.history.latest() != nullptr && sameWorld(*c.history.latest(), truth[c.lastDecodedTick]));
    }
}

// ---- Steady-state encode / decode paths do not allocate ------------------------------------
void testEncodeAllocations(test::TestContext& ctx) {
    SnapshotHistory<NsEntity> server(8);
    World world = makeWorld(64);
    BitWriter writer;
    writer.reserveBytes(8192);
    CYKIVE_CHECK(ctx, server.push(1, world).isOk());
    CYKIVE_CHECK(ctx, server.acknowledge(1, 1));
    // Warm up (function-local default T and empty snapshot, writer growth).
    CYKIVE_CHECK(ctx, net::encodeSnapshotForClient(server, 1, 2, world, writer).isOk());
    writer.reset();
    CYKIVE_CHECK(ctx, net::encodeSnapshot(2, world, nullptr, 0, writer).isOk());

    for (auto& e : world) e.state.pos.x += 0.25f; // scalar-only changes
    World churn = world;
    churn.erase(churn.begin() + 10);
    churn.push_back({777, makeEntity(777)});
    const uint64_t before = g_allocations.load();
    for (int round = 0; round < 4; ++round) {
        writer.reset();
        CYKIVE_CHECK(ctx, net::encodeSnapshotForClient(server, 1, 2, world, writer).isOk());
        writer.reset();
        CYKIVE_CHECK(ctx, net::encodeSnapshotForClient(server, 1, 2, churn, writer).isOk());
    }
    const uint64_t used = g_allocations.load() - before;
    if (kExactBudgets) {
        CYKIVE_CHECK_EQ(ctx, used, uint64_t(0));
    } else {
        std::cout << "[NetSnapshot] iterator debugging active: exact encode allocation budget skipped (" << used << ")\n";
    }
}

void testDecodeAllocations(test::TestContext& ctx) {
    constexpr size_t kCapacity = 8;
    World world = makeWorld(64);
    for (auto& e : world) e.state.anim = "an_animation_name_longer_than_sso_" + std::to_string(e.id);

    // Packet sizes for reference (64 entities).
    {
        BitWriter full;
        BitWriter idle;
        BitWriter moved;
        BitWriter spawn;
        World mv = world;
        for (auto& e : mv) e.state.pos.x += 0.25f;
        World sp = world;
        sp.push_back({5000, makeEntity(5000)});
        CYKIVE_CHECK(ctx, net::encodeSnapshot(1, world, nullptr, 0, full).isOk());
        CYKIVE_CHECK(ctx, net::encodeSnapshot(2, world, &world, 1, idle).isOk());
        CYKIVE_CHECK(ctx, net::encodeSnapshot(2, mv, &world, 1, moved).isOk());
        CYKIVE_CHECK(ctx, net::encodeSnapshot(2, sp, &world, 1, spawn).isOk());
        std::cout << "[NetSnapshot] 64 entities: full=" << full.bitLength() << "b idle=" << idle.bitLength()
                  << "b allMoved=" << moved.bitLength() << "b spawnOne=" << spawn.bitLength() << "b\n";
        CYKIVE_CHECK_EQ(ctx, idle.bitLength(), size_t(97U + 2U + 64U));
        CYKIVE_CHECK(ctx, spawn.bitLength() < idle.bitLength() + 64U + 200U);
    }

    SnapshotHistory<NsEntity> client(kCapacity);
    BitWriter w;
    w.reserveBytes(16384);
    CYKIVE_CHECK(ctx, net::encodeSnapshot(1, world, nullptr, 0, w).isOk());
    CYKIVE_CHECK(ctx, net::decodeSnapshotBytes(w.buffer(), client).isOk());

    World prev = world;
    World cur = world;
    uint32_t tick = 1;
    uint64_t measured = 0;
    constexpr int kWarmup = static_cast<int>(kCapacity) + 2; // every ring slot holds a snapshot
    constexpr int kRounds = 32;
    bool allOk = true;
    for (int r = 0; r < kWarmup + kRounds; ++r) {
        for (size_t i = 0; i < cur.size(); ++i) {
            cur[i].state.pos.x += 0.25f;
            if (i % 9U == static_cast<size_t>(r) % 9U) cur[i].state.health -= 1;
        }
        w.reset();
        allOk = allOk && net::encodeSnapshot(tick + 1, cur, &prev, tick, w).isOk();
        const uint64_t before = g_allocations.load();
        Status st = net::decodeSnapshotBytes(w.buffer(), client);
        const uint64_t used = g_allocations.load() - before;
        allOk = allOk && st.isOk() && sameWorld(*client.latest(), cur);
        if (r >= kWarmup) measured += used;
        prev = cur;
        ++tick;
    }
    CYKIVE_CHECK(ctx, allOk);
    std::cout << "[NetSnapshot] decode allocations over " << kRounds << " steady-state packets (64 entities): "
              << measured << "\n";
    if (kExactBudgets) {
        CYKIVE_CHECK_EQ(ctx, measured, uint64_t(0));
    }
}

void testClearForgetsAcknowledgements(test::TestContext& ctx) {
    SnapshotHistory<NsEntity> h(8);
    CYKIVE_CHECK(ctx, h.push(10, makeWorld(2)).isOk());
    CYKIVE_CHECK(ctx, h.acknowledge(1, 10));
    CYKIVE_CHECK(ctx, h.baselineTick(1).has_value());
    h.clear(); // tick restart (new match)
    CYKIVE_CHECK(ctx, h.push(1, makeWorld(2)).isOk());
    CYKIVE_CHECK(ctx, h.acknowledge(1, 1)); // a small tick is accepted again after clear()
    CYKIVE_CHECK(ctx, h.baselineTick(1).has_value() && *h.baselineTick(1) == 1U);
}

} // namespace

int main() {
    test::TestContext ctx;
    testHistoryBasics(ctx);
    testTickWraparound(ctx);
    testPacketRoundTrip(ctx);
    testRejections(ctx);
    testLossySimulation(ctx);
    testEncodeAllocations(ctx);
    testDecodeAllocations(ctx);
    testClearForgetsAcknowledgements(ctx);
    return ctx.summary("NetSnapshotRegression");
}
