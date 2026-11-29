// Game-oriented benchmark: save/load of a 10k-entity world, a small hot-path struct, netcode
// deltas (per entity and batched), bulk arrays, and a hand-written lower-bound encoder that
// produces the exact same bytes as BinaryWriter (bench/LowerBound.h).
// Counts heap allocations through a global operator new. Build: -DCYKIVE_BUILD_BENCHMARKS=ON.
#include "cykive/CyKive.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <vector>

// ---- Global allocation counter ------------------------------------------------
static std::atomic<uint64_t> g_allocs{0};
static std::atomic<uint64_t> g_allocBytes{0};
// GCC flags free() on memory from the replaced operator new as a mismatch; here both sides are
// the malloc/free pair on purpose.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
void* operator new(size_t n) {
    g_allocs.fetch_add(1, std::memory_order_relaxed);
    g_allocBytes.fetch_add(n, std::memory_order_relaxed);
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }

using namespace cykive;
using Clock = std::chrono::steady_clock;

struct Vec3 { float x = 0, y = 0, z = 0; };
struct Quat { float x = 0, y = 0, z = 0, w = 1; };
struct Transform { Vec3 pos; Quat rot; Vec3 scale{1, 1, 1}; };
struct Entity {
    uint32_t id = 0;
    std::string name;
    Transform xf;
    int32_t health = 100;
    int32_t armor = 0;
    uint8_t team = 0;
    bool alive = true;
    std::vector<uint32_t> inventory;
};
struct World {
    uint64_t seed = 0;
    std::string levelName;
    std::vector<Entity> entities;
};

namespace cykive {
template <> struct TypeSchema<Vec3> {
    static constexpr std::string_view kTypeName = "g.Vec3"; static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("x", &Vec3::x); s.template field<2>("y", &Vec3::y); s.template field<3>("z", &Vec3::z); }
};
template <> struct TypeSchema<Quat> {
    static constexpr std::string_view kTypeName = "g.Quat"; static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("x", &Quat::x); s.template field<2>("y", &Quat::y); s.template field<3>("z", &Quat::z); s.template field<4>("w", &Quat::w); }
};
template <> struct TypeSchema<Transform> {
    static constexpr std::string_view kTypeName = "g.Transform"; static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("pos", &Transform::pos); s.template field<2>("rot", &Transform::rot); s.template field<3>("scale", &Transform::scale); }
};
template <> struct TypeSchema<Entity> {
    static constexpr std::string_view kTypeName = "g.Entity"; static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("id", &Entity::id);
        s.template field<2>("name", &Entity::name);
        s.template field<3>("xf", &Entity::xf);
        s.template field<4>("health", &Entity::health).defaultValue(100).range(0, 100);
        s.template field<5>("armor", &Entity::armor);
        s.template field<6>("team", &Entity::team);
        s.template field<7>("alive", &Entity::alive);
        s.template field<8>("inventory", &Entity::inventory);
    }
};
template <> struct TypeSchema<World> {
    static constexpr std::string_view kTypeName = "g.World"; static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("seed", &World::seed); s.template field<2>("levelName", &World::levelName); s.template field<3>("entities", &World::entities); }
};
} // namespace cykive

#include "LowerBound.h"
static World makeWorld(size_t n) {
    World w; w.seed = 1234; w.levelName = "Level_03_Forest";
    w.entities.resize(n);
    for (size_t i = 0; i < n; ++i) {
        auto& e = w.entities[i];
        e.id = uint32_t(i); e.name = "Goblin_" + std::to_string(i);
        e.xf.pos = {float(i), 1.5f, float(i) * 0.5f}; e.xf.rot = {0, 0.38f, 0, 0.92f};
        e.health = int32_t(i % 100); e.team = uint8_t(i % 4);
        e.inventory = {101, 202, uint32_t(i)};
    }
    return w;
}

struct Meas { double ns; double allocs; };
template <typename F>
static Meas measure(int iters, F&& f) {
    f();  // warmup
    const uint64_t a0 = g_allocs.load();
    const auto t0 = Clock::now();
    for (int i = 0; i < iters; ++i) f();
    const auto t1 = Clock::now();
    const uint64_t a1 = g_allocs.load();
    return {std::chrono::duration<double, std::nano>(t1 - t0).count() / iters, double(a1 - a0) / iters};
}

int main() {
    std::printf("SIMD backend: %s\n\n", std::string(simdBackendName(activeSimdBackend())).c_str());

    // ---- A. Save game: 10k entities ----
    {
        World w = makeWorld(10000);
        std::vector<uint8_t> bin;
        auto mw = measure(20, [&] { bin = BinaryWriter::writeDocument(w).value(); });
        BinaryWriter reusedWriter;
        std::vector<uint8_t> reusedOut;
        auto mwr = measure(20, [&] { (void)reusedWriter.writeDocumentTo(reusedOut, w); });
        World r;
        auto mr = measure(20, [&] { (void)BinaryReader::readDocument(bin, r); });
        WriteOptions nc; nc.computeChecksum = false;
        auto mwNc = measure(20, [&] { bin = BinaryWriter::writeDocument(w, nc).value(); });
        std::printf("[A] Save 10k entities: size=%zu B (%.1f B/entity)\n", bin.size(), double(bin.size()) / 10000);
        std::printf("    write: %.2f ms (%.0f ns/entity, %.1f allocs/entity) | no checksum: %.2f ms\n", mw.ns / 1e6, mw.ns / 10000, mw.allocs / 10000, mwNc.ns / 1e6);
        std::printf("    write, reused BinaryWriter + buffer (writeDocumentTo): %.2f ms (%.0f ns/entity, %.2f allocs/entity)\n", mwr.ns / 1e6, mwr.ns / 10000, mwr.allocs / 10000);
        std::printf("    read : %.2f ms (%.0f ns/entity, %.1f allocs/entity)\n", mr.ns / 1e6, mr.ns / 10000, mr.allocs / 10000);
        std::string js;
        auto mj = measure(3, [&] { js = JsonWriter::writeToString(w).value(); });
        auto mjr = measure(3, [&] { (void)JsonReader::readFromString(js, r); });
        std::printf("    JSON : %zu B, write %.1f ms (%.1f allocs/entity), read %.1f ms (%.1f allocs/entity)\n", js.size(), mj.ns / 1e6, mj.allocs / 10000, mjr.ns / 1e6, mjr.allocs / 10000);
        WriteOptions emb; emb.embedSchema = true;
        auto binE = BinaryWriter::writeDocument(w, emb).value();
        auto md = measure(3, [&] { (void)DynamicDocument::readFromBytes(binE); });
        std::printf("    DynamicDocument read: %.1f ms (%.1f allocs/entity)\n", md.ns / 1e6, md.allocs / 10000);
    }

    // ---- B. Single small struct hot path ----
    {
        Transform t; t.pos = {1, 2, 3};
        std::vector<uint8_t> bin;
        auto mw = measure(200000, [&] { bin = BinaryWriter::writeDocument(t).value(); });
        Transform o;
        auto mr = measure(200000, [&] { (void)BinaryReader::readDocument(bin, o); });
        std::printf("\n[B] Transform (40 B raw): doc=%zu B, write %.0f ns (%.1f allocs), read %.0f ns (%.1f allocs)\n", bin.size(), mw.ns, mw.allocs, mr.ns, mr.allocs);
    }

    // ---- C. Netcode: 256 entities, per-tick delta, ~25% move, ~5% take damage ----
    {
        World w = makeWorld(256);
        std::vector<Entity> base = w.entities;
        std::vector<Entity> cur = w.entities;
        uint64_t rng = 7;
        auto nxt = [&] { rng = rng * 6364136223846793005ULL + 1442695040888963407ULL; return uint32_t(rng >> 33); };
        size_t totalBytes = 0; int ticks = 200;
        double encNs = 0, decNs = 0; uint64_t encAllocs = 0, decAllocs = 0; size_t changedEntities = 0;
        for (int tick = 0; tick < ticks; ++tick) {
            for (auto& e : cur) {
                if (nxt() % 4 == 0) { e.xf.pos.x += 0.1f; e.xf.pos.z -= 0.05f; }
                if (nxt() % 20 == 0) e.health = std::max(0, e.health - 7);
            }
            std::vector<std::vector<uint8_t>> deltas(cur.size());
            uint64_t a0 = g_allocs.load(); auto t0 = Clock::now();
            for (size_t i = 0; i < cur.size(); ++i) {
                if (!DeltaCodec::equals(base[i], cur[i])) deltas[i] = DeltaCodec::encodeDelta(base[i], cur[i]).value();
            }
            auto t1 = Clock::now(); uint64_t a1 = g_allocs.load();
            for (size_t i = 0; i < cur.size(); ++i) if (!deltas[i].empty()) { totalBytes += deltas[i].size(); ++changedEntities; }
            std::vector<Entity> client = base;
            uint64_t a2 = g_allocs.load(); auto t2 = Clock::now();
            for (size_t i = 0; i < cur.size(); ++i) if (!deltas[i].empty()) (void)DeltaCodec::applyDeltaBytes(client[i], deltas[i]);
            auto t3 = Clock::now(); uint64_t a3 = g_allocs.load();
            encNs += std::chrono::duration<double, std::nano>(t1 - t0).count();
            decNs += std::chrono::duration<double, std::nano>(t3 - t2).count();
            encAllocs += a1 - a0; decAllocs += a3 - a2;
            base = cur;
        }
        std::printf("\n[C] Netcode 256 entities x %d ticks: %.1f changed entities/tick\n", ticks, double(changedEntities) / ticks);
        std::printf("    bytes/tick=%.0f (%.1f B per changed entity, incl. 4 B fingerprint header)\n", double(totalBytes) / ticks, double(totalBytes) / double(changedEntities));
        std::printf("    encode (equals+encode for all 256): %.1f us/tick (%.0f allocs/tick)\n", encNs / ticks / 1e3, double(encAllocs) / ticks);
        std::printf("    apply: %.1f us/tick (%.0f allocs/tick)\n", decNs / ticks / 1e3, double(decAllocs) / ticks);

        // Batched packet: one header per tick, then 1 bit per unchanged entity.
        {
            World w2 = makeWorld(256);
            std::vector<Entity> b2 = w2.entities, c2 = w2.entities, cl2 = w2.entities;
            uint64_t r2 = 7;
            auto nx2 = [&] { r2 = r2 * 6364136223846793005ULL + 1442695040888963407ULL; return uint32_t(r2 >> 33); };
            BitWriter pw; pw.reserveBytes(4096);
            size_t bytes = 0; double eNs = 0, dNs = 0; uint64_t eA = 0, dA = 0; bool okAll = true;
            for (int tick = 0; tick < ticks; ++tick) {
                for (auto& e : c2) {
                    if (nx2() % 4 == 0) { e.xf.pos.x += 0.1f; e.xf.pos.z -= 0.05f; }
                    if (nx2() % 20 == 0) e.health = std::max(0, e.health - 7);
                }
                uint64_t a0 = g_allocs.load(); auto t0 = Clock::now();
                pw.reset();
                DeltaCodec::writeDeltaHeader<Entity>(pw);
                for (size_t i = 0; i < c2.size(); ++i) okAll &= DeltaCodec::writeDeltaBody(b2[i], c2[i], pw).isOk();
                auto t1 = Clock::now(); uint64_t a1 = g_allocs.load();
                bytes += pw.byteLength();
                uint64_t a2 = g_allocs.load(); auto t2 = Clock::now();
                BitReader pr(pw.buffer());
                okAll &= DeltaCodec::readDeltaHeader<Entity>(pr).isOk();
                for (size_t i = 0; i < cl2.size(); ++i) okAll &= DeltaCodec::applyDeltaBody(cl2[i], pr).isOk();
                auto t3 = Clock::now(); uint64_t a3 = g_allocs.load();
                eNs += std::chrono::duration<double, std::nano>(t1 - t0).count();
                dNs += std::chrono::duration<double, std::nano>(t3 - t2).count();
                eA += a1 - a0; dA += a3 - a2;
                b2 = c2;
            }
            bool same = true;
            for (size_t i = 0; i < c2.size(); ++i) same &= DeltaCodec::equals(cl2[i], c2[i]);
            std::printf("    batched packet: %.0f B/tick (%.1f B per changed entity), encode %.1f us/tick (%.0f allocs), apply %.1f us/tick (%.0f allocs), ok=%d match=%d\n",
                        double(bytes) / ticks, double(bytes) / double(changedEntities), eNs / ticks / 1e3, double(eA) / ticks, dNs / ticks / 1e3, double(dA) / ticks, int(okAll), int(same));
        }

        // Manual hand-packed baseline for the same change: 10-bit entity idx + 2x 16-bit quantized pos + 7-bit health
        BitWriter bw;
        auto mq = measure(100000, [&] { bw.reset(); (void)bw.writeBits(5, 10); (void)bw.writeQuantizedFloat(12.3f, -512, 512, 16); (void)bw.writeQuantizedFloat(-4.f, -512, 512, 16); (void)bw.writeRangedInt(93, 0, 100); });
        std::printf("    hand-packed BitWriter equivalent: %zu B, %.0f ns\n", bw.byteLength(), mq.ns);
    }

    // ---- D. Bulk float array (mesh / heightmap) ----
    {
        World w; w.entities.resize(1); w.entities[0].inventory.assign(4 * 1024 * 1024, 7u);
        std::vector<uint8_t> bin;
        auto mw = measure(10, [&] { bin = BinaryWriter::writeDocument(w).value(); });
        World r;
        auto mr = measure(10, [&] { (void)BinaryReader::readDocument(bin, r); });
        auto mx = measure(10, [&] { volatile uint64_t h = xxh64(bin.data(), bin.size(), 0); (void)h; });
        std::vector<uint8_t> cp(bin.size());
        auto mm = measure(10, [&] { std::memcpy(cp.data(), bin.data(), bin.size()); });
        const double mb = double(bin.size());
        std::printf("\n[D] Bulk 16 MiB uint32 array: write %.2f GB/s (%.0f allocs), read %.2f GB/s | xxh64 %.2f GB/s | memcpy %.2f GB/s\n",
                    mb / mw.ns, mw.allocs, mb / mr.ns, mb / mx.ns, mb / mm.ns);
    }
    // ---- E. Same wire format, single-pass encoder with reusable scratch buffers ----
    {
        World w = makeWorld(10000);
        auto ref = BinaryWriter::writeDocument(w).value();
        lb::Enc enc;
        const auto& mine = enc.world(w);
        std::printf("\n[E] Lower bound, identical bytes to BinaryWriter: %s (%zu vs %zu B)\n", (mine == ref) ? "YES" : "NO", mine.size(), ref.size());
        auto me = measure(20, [&] { (void)enc.world(w); });
        std::printf("    world write: %.2f ms (%.0f ns/entity, %.2f allocs/entity) incl. XXH64\n", me.ns / 1e6, me.ns / 10000, me.allocs / 10000);
        Transform t; t.pos = {1, 2, 3};
        auto refT = BinaryWriter::writeDocument(t).value();
        const auto& mt = enc.transformDoc(t);
        auto mtt = measure(200000, [&] { (void)enc.transformDoc(t); });
        std::printf("    Transform doc: identical=%s, %.0f ns (%.1f allocs)\n", (mt == refT) ? "YES" : "NO", mtt.ns, mtt.allocs);
    }
    return 0;
}
