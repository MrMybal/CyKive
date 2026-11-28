// Netcode snapshot helper regression: SnapshotHistory ring, per-client baselines and
// baseline-relative snapshot packets over a lossy, reordering, delayed-ack link.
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
// zero-allocation check is only meaningful when iterator debugging is off.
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
    uint32_t id = 0;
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
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("id", &NsEntity::id);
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

using World = std::vector<NsEntity>;

struct Rng {
    uint32_t state;
    uint32_t next() {
        state = state * 1664525U + 1013904223U;
        return state >> 8U;
    }
    bool chance(uint32_t percent) { return next() % 100U < percent; }
};

World makeWorld(size_t n) {
    World w(n);
    for (size_t i = 0; i < n; ++i) {
        w[i].id = static_cast<uint32_t>(i + 1);
        w[i].pos = NsVec2{static_cast<float>(i) * 3.0f, 1.0f};
        w[i].team = static_cast<uint8_t>(i % 2U);
    }
    return w;
}

void stepWorld(World& w, Rng& rng) {
    for (auto& e : w) {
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
        if (!DeltaCodec::equals(a[i], b[i])) return false;
    }
    return true;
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

    // Ticks must be strictly increasing.
    CYKIVE_CHECK_EQ(ctx, h.push(10, makeWorld(1)).code, ErrorCode::InvalidArgument);
    CYKIVE_CHECK_EQ(ctx, h.push(3, makeWorld(1)).code, ErrorCode::InvalidArgument);
    CYKIVE_CHECK_EQ(ctx, h.size(), size_t(4));
    CYKIVE_CHECK(ctx, h.find(10) != nullptr && h.find(10)->size() == 10);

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

// ---- Packet encode / decode ---------------------------------------------------------------
void testPacketRoundTrip(test::TestContext& ctx) {
    SnapshotHistory<NsEntity> server(16);
    SnapshotHistory<NsEntity> client(16);
    World w1 = makeWorld(20);
    World w2 = w1;
    w2[3].pos.x += 1.0f;
    w2[7].anim = "run";

    BitWriter full;
    CYKIVE_CHECK(ctx, net::encodeSnapshot(1, w1, nullptr, 0, full).isOk());
    net::SnapshotPacketInfo info;
    CYKIVE_CHECK(ctx, net::decodeSnapshotBytes(full.buffer(), client, {}, &info).isOk());
    CYKIVE_CHECK(ctx, !info.hasBaseline && info.tick == 1 && info.entityCount == 20);
    CYKIVE_CHECK(ctx, client.find(1) != nullptr && sameWorld(*client.find(1), w1));

    BitWriter delta;
    CYKIVE_CHECK(ctx, net::encodeSnapshot(2, w2, &w1, 1, delta).isOk());
    CYKIVE_CHECK(ctx, delta.byteLength() < full.byteLength() / 4U);
    CYKIVE_CHECK(ctx, net::decodeSnapshotBytes(delta.buffer(), client, {}, &info).isOk());
    CYKIVE_CHECK(ctx, info.hasBaseline && info.baselineTick == 1 && info.tick == 2);
    CYKIVE_CHECK(ctx, client.latest() != nullptr && sameWorld(*client.latest(), w2));

    // Unchanged world against a baseline: header + 1 bit per entity.
    BitWriter idle;
    CYKIVE_CHECK(ctx, net::encodeSnapshot(3, w2, &w2, 2, idle).isOk());
    CYKIVE_CHECK(ctx, idle.bitLength() == 1U + 32U + 32U + 8U + 32U + 20U);

    // Entity count changed: encoder falls back to a full snapshot.
    World w4 = w2;
    w4.push_back(NsEntity{});
    w4.back().id = 99;
    BitWriter grown;
    CYKIVE_CHECK(ctx, net::encodeSnapshot(4, w4, &w2, 2, grown).isOk());
    CYKIVE_CHECK(ctx, net::decodeSnapshotBytes(grown.buffer(), client, {}, &info).isOk());
    CYKIVE_CHECK(ctx, !info.hasBaseline && info.entityCount == 21);
    CYKIVE_CHECK(ctx, sameWorld(*client.latest(), w4));

    // Invalid baseline tick on the encoder side; the writer is left untouched.
    BitWriter bad;
    bad.writeBit(true);
    CYKIVE_CHECK_EQ(ctx, net::encodeSnapshot(5, w4, &w4, 5, bad).code, ErrorCode::InvalidArgument);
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
    w2[0].health = 1;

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
    // Entity count mismatch with the stored baseline.
    {
        SnapshotHistory<NsEntity> client(8);
        CYKIVE_CHECK(ctx, client.push(1, makeWorld(9)).isOk());
        CYKIVE_CHECK_EQ(ctx, net::decodeSnapshotBytes(delta.buffer(), client).code, ErrorCode::DeltaIncompatible);
        CYKIVE_CHECK_EQ(ctx, client.size(), size_t(1));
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
    // Truncated packets never modify the history.
    {
        BitWriter full;
        World big = makeWorld(32);
        for (auto& e : big) e.anim = "a_rather_long_animation_name_" + std::to_string(e.id);
        CYKIVE_CHECK(ctx, net::encodeSnapshot(1, big, nullptr, 0, full).isOk());
        const auto& bytes = full.buffer();
        bool allFailed = true;
        for (size_t len = 0; len + 1 < bytes.size(); len += 3) {
            SnapshotHistory<NsEntity> client(4);
            Status st = net::decodeSnapshotBytes(std::span<const uint8_t>(bytes.data(), len), client);
            allFailed = allFailed && !st.isOk() && client.empty();
        }
        CYKIVE_CHECK(ctx, allFailed);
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
    }
    // Hostile entity count: rejected before allocating.
    {
        BitWriter forged;
        forged.writeBit(false);
        forged.writeBitsFast(1, 32);
        uint64_t count = 1'000'000'000ULL;
        while (count >= 0x80U) {
            forged.writeBitsFast((count & 0x7FU) | 0x80U, 8);
            count >>= 7U;
        }
        forged.writeBitsFast(count, 8);
        DeltaCodec::writeDeltaHeader<NsEntity>(forged);
        for (int i = 0; i < 16; ++i) forged.writeBit(false);
        SnapshotHistory<NsEntity> client(4);
        CYKIVE_CHECK_EQ(ctx, net::decodeSnapshotBytes(forged.buffer(), client).code, ErrorCode::LimitExceeded);
        CYKIVE_CHECK(ctx, client.empty());
    }
    // Overlong varint.
    {
        BitWriter forged;
        forged.writeBit(false);
        forged.writeBitsFast(1, 32);
        for (int i = 0; i < 11; ++i) forged.writeBitsFast(0xFF, 8);
        SnapshotHistory<NsEntity> client(4);
        CYKIVE_CHECK(ctx, !net::decodeSnapshotBytes(forged.buffer(), client).isOk());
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

void testLossySimulation(test::TestContext& ctx) {
    constexpr uint32_t kClientId = 42;
    constexpr uint32_t kTicks = 600;
    Rng rng{2024U};
    SnapshotHistory<NsEntity> server(32);
    SnapshotHistory<NsEntity> client(32);
    std::map<uint32_t, World> truth;
    World world = makeWorld(24);

    std::deque<InFlightPacket> packets;
    std::deque<InFlightAck> acks;
    BitWriter writer;
    writer.reserveBytes(4096);

    uint32_t sent = 0, dropped = 0, decoded = 0, stale = 0, otherErrors = 0, mismatches = 0;
    uint32_t fullPackets = 0, deltaPackets = 0;
    uint64_t fullBytes = 0, deltaBytes = 0;
    uint32_t lastDecodedTick = 0;

    for (uint32_t tick = 1; tick <= kTicks; ++tick) {
        stepWorld(world, rng);
        if (tick == 200) { // spawn
            world.push_back(NsEntity{});
            world.back().id = 1000;
        }
        if (tick == 400) { // despawn
            world.erase(world.begin() + 5);
        }
        truth[tick] = world;
        CYKIVE_CHECK(ctx, server.push(tick, world).isOk());

        // Acks reaching the server this tick.
        while (!acks.empty() && acks.front().deliverAt <= tick) {
            server.acknowledge(kClientId, acks.front().tick);
            acks.pop_front();
        }

        writer.reset();
        Status st = net::encodeSnapshotForClient(server, kClientId, tick, world, writer);
        CYKIVE_CHECK(ctx, st.isOk());
        ++sent;
        const bool isDelta = (writer.buffer()[0] & 1U) != 0;
        if (isDelta) {
            ++deltaPackets;
            deltaBytes += writer.byteLength();
        } else {
            ++fullPackets;
            fullBytes += writer.byteLength();
        }

        // Link: 20% loss, ~7% delayed by two ticks (arrives after newer packets).
        if (rng.chance(20)) {
            ++dropped;
        } else {
            const uint32_t delay = rng.chance(7) ? 2U : 0U;
            InFlightPacket pkt{tick + delay, tick, writer.buffer()};
            // Keep the queue ordered by delivery tick (stable for equal ticks).
            auto it = packets.end();
            while (it != packets.begin() && std::prev(it)->deliverAt > pkt.deliverAt) --it;
            packets.insert(it, std::move(pkt));
        }

        while (!packets.empty() && packets.front().deliverAt <= tick) {
            InFlightPacket pkt = std::move(packets.front());
            packets.pop_front();
            net::SnapshotPacketInfo info;
            Status dst = net::decodeSnapshotBytes(pkt.bytes, client, {}, &info);
            if (dst.isOk()) {
                ++decoded;
                lastDecodedTick = info.tick;
                if (!sameWorld(*client.latest(), truth[info.tick])) ++mismatches;
                // Ack: 15% lost, 1..4 ticks late.
                if (!rng.chance(15)) {
                    acks.push_back(InFlightAck{tick + 1U + rng.next() % 4U, info.tick});
                }
            } else if (dst.code == ErrorCode::InvalidArgument && pkt.tick <= client.latestTick().value_or(0)) {
                ++stale; // reordered packet older than what the client already has: dropped
            } else {
                ++otherErrors;
                std::cerr << "unexpected decode error at tick " << pkt.tick << ": " << dst.toString() << "\n";
            }
        }
    }

    std::cout << "[NetSnapshot] sent=" << sent << " dropped=" << dropped << " decoded=" << decoded
              << " stale=" << stale << " full=" << fullPackets << " delta=" << deltaPackets
              << " avgFull=" << (fullPackets ? fullBytes / fullPackets : 0)
              << " avgDelta=" << (deltaPackets ? deltaBytes / deltaPackets : 0) << "\n";

    CYKIVE_CHECK_EQ(ctx, mismatches, uint32_t(0));
    CYKIVE_CHECK_EQ(ctx, otherErrors, uint32_t(0));
    CYKIVE_CHECK(ctx, dropped > 0);
    CYKIVE_CHECK(ctx, stale > 0);
    CYKIVE_CHECK(ctx, decoded > kTicks / 2U);
    CYKIVE_CHECK(ctx, deltaPackets > fullPackets * 10U);
    CYKIVE_CHECK(ctx, fullPackets >= 3U); // first packet + spawn + despawn
    CYKIVE_CHECK(ctx, deltaPackets > 0 && fullPackets > 0 &&
                          deltaBytes / deltaPackets < fullBytes / fullPackets / 2U);
    CYKIVE_CHECK(ctx, lastDecodedTick > kTicks - 10U);
    CYKIVE_CHECK(ctx, client.latest() != nullptr && sameWorld(*client.latest(), truth[lastDecodedTick]));
}

// ---- Steady-state encode path does not allocate ------------------------------------------
void testEncodeAllocations(test::TestContext& ctx) {
    SnapshotHistory<NsEntity> server(8);
    World world = makeWorld(64);
    BitWriter writer;
    writer.reserveBytes(8192);
    CYKIVE_CHECK(ctx, server.push(1, world).isOk());
    CYKIVE_CHECK(ctx, server.acknowledge(1, 1));
    // Warm up (function-local default T, writer growth).
    CYKIVE_CHECK(ctx, net::encodeSnapshotForClient(server, 1, 2, world, writer).isOk());
    writer.reset();
    CYKIVE_CHECK(ctx, net::encodeSnapshot(2, world, nullptr, 0, writer).isOk());

    for (auto& e : world) e.pos.x += 0.25f; // scalar-only changes
    const uint64_t before = g_allocations.load();
    for (int round = 0; round < 4; ++round) {
        writer.reset();
        CYKIVE_CHECK(ctx, net::encodeSnapshotForClient(server, 1, 2, world, writer).isOk());
    }
    const uint64_t used = g_allocations.load() - before;
    if (kExactBudgets) {
        CYKIVE_CHECK_EQ(ctx, used, uint64_t(0));
    } else {
        std::cout << "[NetSnapshot] iterator debugging active: exact allocation budget skipped (" << used << ")\n";
    }
}

} // namespace

void testClearForgetsAcknowledgements(test::TestContext& ctx) {
    SnapshotHistory<NsEntity> h(8);
    CYKIVE_CHECK(ctx, h.push(10, std::vector<NsEntity>(2)).isOk());
    CYKIVE_CHECK(ctx, h.acknowledge(1, 10));
    CYKIVE_CHECK(ctx, h.baselineTick(1).has_value());
    h.clear(); // tick restart (new match)
    CYKIVE_CHECK(ctx, h.push(1, std::vector<NsEntity>(2)).isOk());
    CYKIVE_CHECK(ctx, h.acknowledge(1, 1)); // a small tick is accepted again after clear()
    CYKIVE_CHECK(ctx, h.baselineTick(1).has_value() && *h.baselineTick(1) == 1U);
}

int main() {
    test::TestContext ctx;
    testHistoryBasics(ctx);
    testPacketRoundTrip(ctx);
    testRejections(ctx);
    testLossySimulation(ctx);
    testEncodeAllocations(ctx);
    testClearForgetsAcknowledgements(ctx);
    return ctx.summary("NetSnapshotRegression");
}
