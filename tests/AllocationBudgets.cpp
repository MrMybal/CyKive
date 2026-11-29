// Allocation-budget regression guard for the game-runtime hot paths. A global operator new
// counts heap allocations; the budgets below are exact for the steady state, so any change
// that reintroduces per-field / per-struct allocations fails this test.
#include "cykive/CyKive.h"
#include "TestHarness.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <new>
#include <string>
#include <vector>

namespace {
std::atomic<uint64_t> g_allocations{0};

// MSVC debug iterators allocate a "container proxy" for every std container, so exact budgets
// are only meaningful when iterator debugging is off (Release / RelWithDebInfo builds).
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL > 0
constexpr bool kExactBudgets = false;
#else
constexpr bool kExactBudgets = true;
#endif
} // namespace

// GCC flags free() on memory from the replaced operator new as a mismatch; here both sides are
// the malloc/free pair on purpose.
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

struct AbVec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};
struct AbQuat {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
};
struct AbTransform {
    AbVec3 pos;
    AbQuat rot;
    AbVec3 scale{1.0f, 1.0f, 1.0f};
};
struct AbEntity {
    uint32_t id = 0;
    std::string name; // short names stay in the small-string buffer
    AbTransform xf;
    int32_t health = 100;
    uint8_t team = 0;
    bool alive = true;
    std::vector<uint32_t> inventory;
};
struct AbWorld {
    uint64_t seed = 0;
    std::vector<AbEntity> entities;
};

} // namespace

namespace cykive {
template <>
struct TypeSchema<AbVec3> {
    static constexpr std::string_view kTypeName = "ab.Vec3";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("x", &AbVec3::x);
        s.template field<2>("y", &AbVec3::y);
        s.template field<3>("z", &AbVec3::z);
    }
};
template <>
struct TypeSchema<AbQuat> {
    static constexpr std::string_view kTypeName = "ab.Quat";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("x", &AbQuat::x);
        s.template field<2>("y", &AbQuat::y);
        s.template field<3>("z", &AbQuat::z);
        s.template field<4>("w", &AbQuat::w);
    }
};
template <>
struct TypeSchema<AbTransform> {
    static constexpr std::string_view kTypeName = "ab.Transform";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("pos", &AbTransform::pos);
        s.template field<2>("rot", &AbTransform::rot);
        s.template field<3>("scale", &AbTransform::scale);
    }
};
template <>
struct TypeSchema<AbEntity> {
    static constexpr std::string_view kTypeName = "ab.Entity";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("id", &AbEntity::id);
        s.template field<2>("name", &AbEntity::name);
        s.template field<3>("xf", &AbEntity::xf);
        s.template field<4>("health", &AbEntity::health).defaultValue(100).range(0, 100);
        s.template field<5>("team", &AbEntity::team);
        s.template field<6>("alive", &AbEntity::alive);
        s.template field<7>("inventory", &AbEntity::inventory);
    }
};
template <>
struct TypeSchema<AbWorld> {
    static constexpr std::string_view kTypeName = "ab.World";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("seed", &AbWorld::seed);
        s.template field<2>("entities", &AbWorld::entities);
    }
};
} // namespace cykive

namespace {

AbWorld makeWorld(size_t count) {
    AbWorld w;
    w.seed = 42;
    w.entities.resize(count);
    for (size_t i = 0; i < count; ++i) {
        AbEntity& e = w.entities[i];
        e.id = static_cast<uint32_t>(i);
        e.name = "npc" + std::to_string(i % 100);
        e.xf.pos = AbVec3{static_cast<float>(i), 0.5f, -static_cast<float>(i)};
        e.team = static_cast<uint8_t>(i % 4);
        e.inventory = {1, 2, 3};
    }
    return w;
}

uint64_t allocs() {
    return g_allocations.load(std::memory_order_relaxed);
}

// Checks `used <= budget` only when budgets are exact for this build configuration.
bool withinBudget(uint64_t used, uint64_t budget) {
    return !kExactBudgets || used <= budget;
}

void testBinaryBudgets(test::TestContext& ctx) {
    constexpr size_t kEntities = 500;
    const AbWorld world = makeWorld(kEntities);

    BinaryWriter writer;
    std::vector<uint8_t> frame;
    CYKIVE_CHECK(ctx, writer.writeDocumentTo(frame, world).isOk()); // warm-up grows the buffers
    const uint64_t w0 = allocs();
    for (int i = 0; i < 5; ++i) {
        CYKIVE_CHECK(ctx, writer.writeDocumentTo(frame, world).isOk());
    }
    CYKIVE_CHECK(ctx, withinBudget(allocs() - w0, 0));

    // Reading allocates the entity array once, then exactly one block per inventory vector.
    AbWorld loaded;
    const uint64_t r0 = allocs();
    CYKIVE_CHECK(ctx, BinaryReader::readDocument(frame, loaded).isOk());
    const uint64_t readAllocs = allocs() - r0;
    CYKIVE_CHECK(ctx, withinBudget(readAllocs, kEntities + 2));
    CYKIVE_CHECK_EQ(ctx, loaded.entities.size(), kEntities);

    // Re-reading into an already sized object reuses its storage entirely.
    const uint64_t r1 = allocs();
    CYKIVE_CHECK(ctx, BinaryReader::readDocument(frame, loaded).isOk());
    CYKIVE_CHECK(ctx, withinBudget(allocs() - r1, kEntities + 2));
}

void testDeltaBudgets(test::TestContext& ctx) {
    AbWorld a = makeWorld(128);
    AbWorld b = a;
    for (size_t i = 0; i < b.entities.size(); i += 3) {
        b.entities[i].xf.pos.x += 1.0f;
        b.entities[i].health -= 5;
    }
    BitWriter packet;
    packet.reserveBytes(4096);
    std::vector<AbEntity> client = a.entities;

    const uint64_t e0 = allocs();
    for (int round = 0; round < 3; ++round) {
        packet.reset();
        DeltaCodec::writeDeltaHeader<AbEntity>(packet);
        for (size_t i = 0; i < a.entities.size(); ++i) {
            CYKIVE_CHECK(ctx, DeltaCodec::writeDeltaBody(a.entities[i], b.entities[i], packet).isOk());
        }
    }
    CYKIVE_CHECK(ctx, withinBudget(allocs() - e0, 0));

    const uint64_t d0 = allocs();
    BitReader reader(packet.buffer());
    CYKIVE_CHECK(ctx, DeltaCodec::readDeltaHeader<AbEntity>(reader).isOk());
    for (auto& e : client) {
        CYKIVE_CHECK(ctx, DeltaCodec::applyDeltaBody(e, reader).isOk());
    }
    CYKIVE_CHECK(ctx, withinBudget(allocs() - d0, 0));
    bool same = true;
    for (size_t i = 0; i < client.size(); ++i) {
        same = same && DeltaCodec::equals(client[i], b.entities[i]);
    }
    CYKIVE_CHECK(ctx, same);
}

} // namespace

int main() {
    test::TestContext ctx;
    testBinaryBudgets(ctx);
    testDeltaBudgets(ctx);
    if (!kExactBudgets) {
        std::cout << "[AllocationBudgets] iterator debugging active: exact budgets skipped\n";
    }
    return ctx.summary("AllocationBudgets");
}
