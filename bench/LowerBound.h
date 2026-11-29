// Hand-written encoder producing the exact CyKive wire format (same bytes as BinaryWriter),
// using per-depth reusable scratch buffers: zero allocations after warm-up.
#pragma once
#include <cstring>
#include <vector>

namespace lb {
using Buf = std::vector<uint8_t>;
struct Enc {
    Buf scratch[8];
    Buf out;
    static void vu(Buf& b, uint64_t v) { while (v >= 0x80) { b.push_back(uint8_t(v | 0x80)); v >>= 7; } b.push_back(uint8_t(v)); }
    static void vs(Buf& b, int64_t v) { vu(b, (uint64_t(v) << 1) ^ uint64_t(v >> 63)); }
    static void raw(Buf& b, const void* p, size_t n) { size_t o = b.size(); b.resize(o + n); std::memcpy(b.data() + o, p, n); }
    static void hdr(Buf& b, uint16_t id, uint8_t wt) { uint8_t t[3] = {uint8_t(id), uint8_t(id >> 8), wt}; raw(b, t, 3); }
    static void f32(Buf& b, uint16_t id, float f) { hdr(b, id, 2); uint32_t u; std::memcpy(&u, &f, 4); if (f != f) u = 0x7FC00000u; raw(b, &u, 4); }
    // Close struct at depth d into depth d-1 (or `dst`).
    static void close(Buf& body, Buf& dst) { vu(dst, body.size()); raw(dst, body.data(), body.size()); }
    void vec3(Buf& dst, int d, const Vec3& v) { Buf& b = scratch[d]; b.clear(); vu(b, 1); vu(b, 3); f32(b, 1, v.x); f32(b, 2, v.y); f32(b, 3, v.z); close(b, dst); }
    void quat(Buf& dst, int d, const Quat& q) { Buf& b = scratch[d]; b.clear(); vu(b, 1); vu(b, 4); f32(b, 1, q.x); f32(b, 2, q.y); f32(b, 3, q.z); f32(b, 4, q.w); close(b, dst); }
    void xf(Buf& dst, int d, const Transform& t) {
        Buf& b = scratch[d]; b.clear(); vu(b, 1); vu(b, 3);
        hdr(b, 1, 5); vec3(b, d + 1, t.pos); hdr(b, 2, 5); quat(b, d + 1, t.rot); hdr(b, 3, 5); vec3(b, d + 1, t.scale);
        close(b, dst);
    }
    void entity(Buf& dst, int d, const Entity& e) {
        Buf& b = scratch[d]; b.clear(); vu(b, 1); vu(b, 8);
        hdr(b, 1, 0); vu(b, e.id);
        hdr(b, 2, 4); vu(b, e.name.size()); raw(b, e.name.data(), e.name.size());
        hdr(b, 3, 5); xf(b, d + 1, e.xf);
        hdr(b, 4, 1); vs(b, e.health);
        hdr(b, 5, 1); vs(b, e.armor);
        hdr(b, 6, 0); vu(b, e.team);
        hdr(b, 7, 0); vu(b, e.alive ? 1 : 0);
        hdr(b, 8, 7); b.push_back(4); vu(b, e.inventory.size()); raw(b, e.inventory.data(), e.inventory.size() * 4);
        close(b, dst);
    }
    template <typename Body>
    const Buf& document(uint64_t rootTypeId, uint32_t rootVersion, Body&& body) {
        out.clear(); out.resize(cykive::kFileHeaderSize);
        body(out);
        cykive::FileHeader h;
        h.flags = cykive::HeaderFlags::Deterministic | cykive::HeaderFlags::HasChecksum;
        h.rootSchemaVersion = rootVersion; h.rootTypeId = rootTypeId;
        h.payloadSize = out.size() - cykive::kFileHeaderSize;
        h.checksumXxh64 = cykive::xxh64(out.data() + cykive::kFileHeaderSize, size_t(h.payloadSize), 0ULL);
        cykive::encodeFileHeader(h, out.data());
        return out;
    }
    const Buf& world(const World& w) {
        return document(cykive::typeIdOf<World>(), 1, [&](Buf& dst) {
            Buf& b = scratch[0]; b.clear(); vu(b, 1); vu(b, 3);
            hdr(b, 1, 0); vu(b, w.seed);
            hdr(b, 2, 4); vu(b, w.levelName.size()); raw(b, w.levelName.data(), w.levelName.size());
            hdr(b, 3, 6);
            Buf& s = scratch[1]; s.clear(); vu(s, w.entities.size()); s.push_back(5);
            for (const auto& e : w.entities) entity(s, 2, e);
            close(s, b);
            close(b, dst);
        });
    }
    const Buf& transformDoc(const Transform& t) {
        return document(cykive::typeIdOf<Transform>(), 1, [&](Buf& dst) { xf(dst, 0, t); });
    }
};
} // namespace lb
