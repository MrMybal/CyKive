#include "cykive/CyKive.h"
#include "TestHarness.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <variant>
#include <optional>
#include <memory>
#include <string_view>
#include <string>
#include <vector>

namespace {

using namespace cykive;

struct Vec3d {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct PrefabEntity {
    std::string name = "EnemyBase";
    int32_t maxHp = 100;
    int32_t hp = 100;
    float moveSpeed = 5.0f;
    Vec3d position{0.0, 0.0, 0.0};
    std::vector<int32_t> inventory{1, 2, 3, 4};
    std::map<std::string, float> stats{{"armor", 10.0f}, {"crit", 0.05f}};
    std::array<uint8_t, 4> color{255, 255, 255, 255};
};

} // namespace

namespace cykive {

template <>
struct TypeSchema<Vec3d> {
    static constexpr std::string_view kTypeName = "delta.Vec3d";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("x", &Vec3d::x);
        s.template field<2>("y", &Vec3d::y);
        s.template field<3>("z", &Vec3d::z);
    }
};

template <>
struct TypeSchema<PrefabEntity> {
    static constexpr std::string_view kTypeName = "delta.PrefabEntity";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("name", &PrefabEntity::name);
        s.template field<2>("maxHp", &PrefabEntity::maxHp);
        s.template field<3>("hp", &PrefabEntity::hp);
        s.template field<4>("moveSpeed", &PrefabEntity::moveSpeed);
        s.template field<5>("position", &PrefabEntity::position);
        s.template field<6>("inventory", &PrefabEntity::inventory);
        s.template field<7>("stats", &PrefabEntity::stats);
        s.template field<8>("color", &PrefabEntity::color);
    }
};

} // namespace cykive

namespace {

void testBitPackingAndQuantization(test::TestContext& ctx) {
    BitWriter bw;
    bw.writeBit(true);
    bw.writeBit(false);
    CYKIVE_CHECK(ctx, bw.writeBits(0x5A, 7).isOk());
    CYKIVE_CHECK(ctx, bw.writeBits(0x123456789ULL, 37).isOk());
    CYKIVE_CHECK(ctx, bw.writeRangedInt(-15, -50, 50).isOk());
    CYKIVE_CHECK(ctx, bw.writeRangedInt(50, -50, 50).isOk());
    // Self-audit #9: Full int64 range [INT64_MIN, INT64_MAX] must not trigger signed overflow UB.
    const int64_t kI64Min = (std::numeric_limits<int64_t>::min)();
    const int64_t kI64Max = (std::numeric_limits<int64_t>::max)();
    CYKIVE_CHECK(ctx, bw.writeRangedInt(kI64Min, kI64Min, kI64Max).isOk());
    CYKIVE_CHECK(ctx, bw.writeRangedInt(kI64Max, kI64Min, kI64Max).isOk());
    CYKIVE_CHECK(ctx, bw.writeRangedInt(-42, kI64Min, kI64Max).isOk());
    CYKIVE_CHECK(ctx, bw.writeQuantizedFloat(0.375f, 0.0f, 1.0f, 12).isOk());
    CYKIVE_CHECK(ctx, bw.writeQuantizedFloat(-12.5f, -100.0f, 100.0f, 16).isOk());

    // Self-audit #10: Non-finite bounds rejected in writeQuantizedFloat.
    BitWriter badQ;
    CYKIVE_CHECK_EQ(
        ctx,
        badQ.writeQuantizedFloat(0.0f, -std::numeric_limits<float>::infinity(), 1.0f, 8).code,
        ErrorCode::InvalidArgument);

    const auto buf = bw.takeBuffer();
    BitReader br(buf);
    bool b0 = false, b1 = true;
    uint64_t v7 = 0, v37 = 0;
    int64_t r0 = 0, r1 = 0, rMin = 0, rMax = 0, rMid = 0;
    float q0 = 0.0f, q1 = 0.0f;

    CYKIVE_CHECK(ctx, br.readBit(b0).isOk() && b0 == true);
    CYKIVE_CHECK(ctx, br.readBit(b1).isOk() && b1 == false);
    CYKIVE_CHECK(ctx, br.readBits(7, v7).isOk() && v7 == (0x5A & 0x7F));
    CYKIVE_CHECK(ctx, br.readBits(37, v37).isOk() && v37 == 0x123456789ULL);
    CYKIVE_CHECK(ctx, br.readRangedInt(-50, 50, r0).isOk() && r0 == -15);
    CYKIVE_CHECK(ctx, br.readRangedInt(-50, 50, r1).isOk() && r1 == 50);
    CYKIVE_CHECK(ctx, br.readRangedInt(kI64Min, kI64Max, rMin).isOk() && rMin == kI64Min);
    CYKIVE_CHECK(ctx, br.readRangedInt(kI64Min, kI64Max, rMax).isOk() && rMax == kI64Max);
    CYKIVE_CHECK(ctx, br.readRangedInt(kI64Min, kI64Max, rMid).isOk() && rMid == -42);
    CYKIVE_CHECK(ctx, br.readQuantizedFloat(0.0f, 1.0f, 12, q0).isOk());
    CYKIVE_CHECK(ctx, std::abs(q0 - 0.375f) < 1e-3f);
    CYKIVE_CHECK(ctx, br.readQuantizedFloat(-100.0f, 100.0f, 16, q1).isOk());
    CYKIVE_CHECK(ctx, std::abs(q1 - (-12.5f)) < 5e-3f);
}

void testSmallestThreeQuaternions(test::TestContext& ctx) {
    struct QuatSample { float x, y, z, w; };
    const std::array<QuatSample, 6> samples = {{
        {0.0f, 0.0f, 0.0f, 1.0f},
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, -1.0f, 0.0f, 0.0f},
        {0.5f, 0.5f, 0.5f, 0.5f},
        {-0.270598f, 0.653281f, -0.653281f, -0.270598f},
        {0.183013f, -0.683013f, 0.183013f, 0.683013f}
    }};

    for (uint32_t bitsPerComp : {uint32_t(10), uint32_t(12)}) {
        BitWriter bw;
        for (const auto& q : samples) {
            CYKIVE_CHECK(ctx, bw.writeUnitQuatSmallestThree(q.x, q.y, q.z, q.w, bitsPerComp).isOk());
        }
        // Verify exact bit count: (2 + 3 * bitsPerComp) * samples.size().
        CYKIVE_CHECK_EQ(ctx, bw.bitLength(), size_t(2 + 3 * bitsPerComp) * samples.size());

        BitReader br(bw.buffer());
        const float maxAngleErrRad = (bitsPerComp == 10) ? 0.003f : 0.001f;
        for (const auto& q : samples) {
            float dx = 0, dy = 0, dz = 0, dw = 0;
            CYKIVE_CHECK(ctx, br.readUnitQuatSmallestThree(dx, dy, dz, dw, bitsPerComp).isOk());
            // Account for q == -q sign equivalence via |dot(q, d)|.
            const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
            const float dot = std::abs((q.x * dx + q.y * dy + q.z * dz + q.w * dw) / len);
            const float clampedDot = dot > 1.0f ? 1.0f : dot;
            const float angleErr = 2.0f * std::acos(clampedDot);
            CYKIVE_CHECK(ctx, angleErr < maxAngleErrRad);
        }
    }
}

void testChainedDeltasAndPrefabOverrides(test::TestContext& ctx) {
    // 1) Identical objects -> minimal zero-change delta.
    PrefabEntity base;
    auto emptyDelta = DeltaCodec::encodeDelta(base, base);
    CYKIVE_CHECK(ctx, emptyDelta.isOk());
    auto fullBin = BinaryWriter::writeDocument(base);
    CYKIVE_CHECK(ctx, fullBin.isOk());
    CYKIVE_CHECK(ctx, emptyDelta.value().size() < fullBin.value().size());

    // 2) Chained multiplayer / Undo-Redo deltas: s0 -> s1 -> s2 -> s3.
    PrefabEntity s0 = base;
    PrefabEntity s1 = s0;
    s1.hp = 85;
    s1.position.x = 12.5;
    s1.inventory[2] = 99;

    PrefabEntity s2 = s1;
    s2.stats["armor"] = 25.0f;
    s2.stats["haste"] = 1.2f;
    s2.stats.erase("crit");
    s2.color[0] = 128;

    PrefabEntity s3 = s2;
    s3.inventory.push_back(777); // Size change triggers full vector update.
    s3.name = "BossVariant";

    auto d01 = DeltaCodec::encodeDelta(s0, s1);
    auto d12 = DeltaCodec::encodeDelta(s1, s2);
    auto d23 = DeltaCodec::encodeDelta(s2, s3);
    CYKIVE_CHECK(ctx, d01.isOk() && d12.isOk() && d23.isOk());
    // Single-field / few-field delta must be much smaller than full serialized document.
    CYKIVE_CHECK(ctx, d01.value().size() < fullBin.value().size());

    PrefabEntity replay = s0;
    CYKIVE_CHECK(ctx, DeltaCodec::applyDeltaBytes(replay, d01.value()).isOk());
    CYKIVE_CHECK(ctx, DeltaCodec::equals(replay, s1));
    CYKIVE_CHECK(ctx, DeltaCodec::applyDeltaBytes(replay, d12.value()).isOk());
    CYKIVE_CHECK(ctx, DeltaCodec::equals(replay, s2));
    CYKIVE_CHECK(ctx, DeltaCodec::applyDeltaBytes(replay, d23.value()).isOk());
    CYKIVE_CHECK(ctx, DeltaCodec::equals(replay, s3));

    // 3) CyECS Prefab + Overrides workflow:
    // Designer creates an instance overriding ONLY `name` and `position.x`.
    PrefabEntity instance = base;
    instance.name = "Guard_EastGate";
    instance.position.x = 42.0;
    auto prefabOverrides = DeltaCodec::encodeDelta(base, instance);
    CYKIVE_CHECK(ctx, prefabOverrides.isOk());

    // Later, the base Prefab is updated (maxHp buffed 100 -> 150, moveSpeed 5.0 -> 6.5).
    PrefabEntity updatedPrefab = base;
    updatedPrefab.maxHp = 150;
    updatedPrefab.hp = 150;
    updatedPrefab.moveSpeed = 6.5f;

    // Instantiating from updatedPrefab + applying saved overrides preserves overrides
    // AND inherits the updated prefab's new maxHp and moveSpeed!
    PrefabEntity rebuiltInstance = updatedPrefab;
    CYKIVE_CHECK(ctx, DeltaCodec::applyDeltaBytes(rebuiltInstance, prefabOverrides.value()).isOk());
    CYKIVE_CHECK_EQ(ctx, rebuiltInstance.name, std::string("Guard_EastGate"));
    CYKIVE_CHECK(ctx, std::abs(rebuiltInstance.position.x - 42.0) < 1e-12);
    CYKIVE_CHECK_EQ(ctx, rebuiltInstance.maxHp, 150);
    CYKIVE_CHECK(ctx, std::abs(rebuiltInstance.moveSpeed - 6.5f) < 1e-6f);

    // 4) Applying delta of incompatible type must return DeltaIncompatible.
    Vec3d wrongTarget{};
    CYKIVE_CHECK_EQ(
        ctx,
        DeltaCodec::applyDeltaBytes(wrongTarget, prefabOverrides.value()).code,
        ErrorCode::DeltaIncompatible);
}

// ---- Compact netcode deltas -------------------------------------------------------------
struct NetQuat {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
};
struct NetEntity {
    uint32_t id = 0;
    float px = 0.0f;
    float py = 0.0f;
    int32_t health = 100;
    bool alive = true;
    NetQuat rot;
    std::vector<int32_t> slots{0, 0, 0};
};
} // namespace

namespace cykive {
template <>
struct TypeSchema<NetQuat> {
    static constexpr std::string_view kTypeName = "delta.NetQuat";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("x", &NetQuat::x);
        s.template field<2>("y", &NetQuat::y);
        s.template field<3>("z", &NetQuat::z);
        s.template field<4>("w", &NetQuat::w);
    }
};
template <>
struct DeltaValueCodec<NetQuat> {
    static void write(const NetQuat& q, BitWriter& w) { (void)w.writeUnitQuatSmallestThree(q.x, q.y, q.z, q.w, 12); }
    static Status read(NetQuat& q, BitReader& r) { return r.readUnitQuatSmallestThree(q.x, q.y, q.z, q.w, 12); }
};
template <>
struct TypeSchema<NetEntity> {
    static constexpr std::string_view kTypeName = "delta.NetEntity";
    static constexpr SchemaVersion kVersion = 2;
    static void describe(auto& s) {
        s.template field<1>("id", &NetEntity::id);
        s.template field<2>("px", &NetEntity::px).range(-512.0, 512.0, 0.01);
        s.template field<3>("py", &NetEntity::py).range(-512.0, 512.0);
        s.template field<4>("health", &NetEntity::health);
        s.template field<5>("alive", &NetEntity::alive);
        s.template field<6>("rot", &NetEntity::rot);
        s.template field<7>("slots", &NetEntity::slots);
    }
};
} // namespace cykive

namespace {

void testCompactNetcodeDeltas(test::TestContext& ctx) {
    NetEntity base;
    base.id = 7;
    NetEntity moved = base;
    moved.px = 12.25f;

    // Lossless: header (4 B) + 1 root bit + 2 field bits + 32-bit float ~ 9 bytes.
    auto d = DeltaCodec::encodeDelta(base, moved);
    CYKIVE_CHECK(ctx, d.isOk());
    CYKIVE_CHECK(ctx, d.value().size() <= 9);
    NetEntity client = base;
    CYKIVE_CHECK(ctx, DeltaCodec::applyDeltaBytes(client, d.value()).isOk());
    CYKIVE_CHECK_EQ(ctx, client.px, moved.px);

    // Unchanged object: header + a single bit.
    CYKIVE_CHECK_EQ(ctx, DeltaCodec::encodeDelta(base, base).value().size(), size_t(5));

    // Trailing data after a complete delta is rejected.
    std::vector<uint8_t> padded = d.value();
    padded.push_back(0xFF);
    NetEntity t2 = base;
    CYKIVE_CHECK_EQ(ctx, DeltaCodec::applyDeltaBytes(t2, padded).code, ErrorCode::InvalidFormat);

    // Fingerprint mismatch (other type) is rejected.
    PrefabEntity other;
    CYKIVE_CHECK_EQ(ctx, DeltaCodec::applyDeltaBytes(other, d.value()).code, ErrorCode::DeltaIncompatible);

    // Opt-in quantization uses .range(): step 0.01 over [-512, 512] -> 17 bits instead of 32.
    DeltaOptions q;
    q.quantizeRangedFloats = true;
    auto dq = DeltaCodec::encodeDelta(base, moved, q);
    CYKIVE_CHECK(ctx, dq.isOk() && dq.value().size() < d.value().size());
    NetEntity cq = base;
    CYKIVE_CHECK(ctx, DeltaCodec::applyDeltaBytes(cq, dq.value(), q).isOk());
    CYKIVE_CHECK(ctx, std::fabs(cq.px - moved.px) <= 0.01f);
    // Out-of-range values are not clamped: they fall back to exact raw bits.
    NetEntity far = base;
    far.py = 9000.5f;
    NetEntity cf = base;
    CYKIVE_CHECK(ctx, DeltaCodec::applyDeltaBytes(cf, DeltaCodec::encodeDelta(base, far, q).value(), q).isOk());
    CYKIVE_CHECK_EQ(ctx, cf.py, far.py);

    // Custom DeltaValueCodec: smallest-three quaternion (2 + 3*12 bits).
    NetEntity turned = base;
    turned.rot = NetQuat{0.0f, 0.70710677f, 0.0f, 0.70710677f};
    NetEntity ct = base;
    CYKIVE_CHECK(ctx, DeltaCodec::applyDeltaBytes(ct, DeltaCodec::encodeDelta(base, turned).value()).isOk());
    CYKIVE_CHECK(ctx, std::fabs(ct.rot.y - turned.rot.y) < 1e-3f && std::fabs(ct.rot.w - turned.rot.w) < 1e-3f);

    // Masked sequence deltas carry the element count: a receiver whose baseline has a different
    // size gets DeltaIncompatible instead of silently mis-decoding the rest of the stream.
    NetEntity slotChange = base;
    slotChange.slots[1] = 5;
    auto ds = DeltaCodec::encodeDelta(base, slotChange).value();
    NetEntity desynced = base;
    desynced.slots.push_back(1);
    CYKIVE_CHECK_EQ(ctx, DeltaCodec::applyDeltaBytes(desynced, ds).code, ErrorCode::DeltaIncompatible);
    NetEntity synced = base;
    CYKIVE_CHECK(ctx, DeltaCodec::applyDeltaBytes(synced, ds).isOk());
    CYKIVE_CHECK(ctx, synced.slots == slotChange.slots);

    // Batched packet: one header, then one body per entity (1 bit when unchanged).
    std::vector<NetEntity> serverBase(64), serverCur(64), clientState(64);
    for (size_t i = 0; i < serverBase.size(); ++i) {
        serverBase[i].id = static_cast<uint32_t>(i);
        serverCur[i] = serverBase[i];
        clientState[i] = serverBase[i];
        if (i % 8 == 0) serverCur[i].health -= 10;
        if (i % 5 == 0) serverCur[i].alive = false;
    }
    BitWriter packet;
    DeltaCodec::writeDeltaHeader<NetEntity>(packet);
    bool ok = true;
    for (size_t i = 0; i < serverCur.size(); ++i) ok &= DeltaCodec::writeDeltaBody(serverBase[i], serverCur[i], packet).isOk();
    CYKIVE_CHECK(ctx, ok);
    CYKIVE_CHECK(ctx, packet.byteLength() < 56); // 45 unchanged entities cost 1 bit each
    BitReader pr(packet.buffer());
    CYKIVE_CHECK(ctx, DeltaCodec::readDeltaHeader<NetEntity>(pr).isOk());
    for (size_t i = 0; i < clientState.size(); ++i) ok &= DeltaCodec::applyDeltaBody(clientState[i], pr).isOk();
    CYKIVE_CHECK(ctx, ok);
    CYKIVE_CHECK(ctx, pr.atPaddedEnd());
    bool same = true;
    for (size_t i = 0; i < clientState.size(); ++i) same &= DeltaCodec::equals(clientState[i], serverCur[i]);
    CYKIVE_CHECK(ctx, same);

    // Speculative nested writes leave no stray bits behind.
    BitWriter bw;
    bw.writeBitsFast(0x1FF, 9);
    bw.truncateBits(3);
    CYKIVE_CHECK_EQ(ctx, bw.bitLength(), size_t(3));
    CYKIVE_CHECK_EQ(ctx, bw.buffer().size(), size_t(1));
    CYKIVE_CHECK_EQ(ctx, bw.buffer()[0], uint8_t(0x07));
}

// ---- Review regressions -----------------------------------------------------------------
struct ViewEntity {
    std::string_view label;
    int32_t hp = 0;
};
struct WideRange {
    double x = 0.0;
};
} // namespace

namespace cykive {
template <>
struct TypeSchema<ViewEntity> {
    static constexpr std::string_view kTypeName = "delta.ViewEntity";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("label", &ViewEntity::label);
        s.template field<2>("hp", &ViewEntity::hp);
    }
};
template <>
struct TypeSchema<WideRange> {
    static constexpr std::string_view kTypeName = "delta.WideRange";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("x", &WideRange::x)
            .range(std::numeric_limits<double>::lowest(), (std::numeric_limits<double>::max)());
    }
};
} // namespace cykive

namespace {

void testDeltaReviewRegressions(test::TestContext& ctx) {
    // A delta never produces a zero-copy view into the (short-lived) packet.
    ViewEntity a{"alpha", 1};
    ViewEntity b{"bravo", 2};
    auto d = DeltaCodec::encodeDelta(a, b);
    CYKIVE_CHECK(ctx, d.isOk());
    ViewEntity t = a;
    CYKIVE_CHECK_EQ(ctx, DeltaCodec::applyDeltaBytes(t, d.value()).code, ErrorCode::InvalidArgument);

    // An "unbounded" editor range is not quantized (it used to decode as NaN).
    DeltaOptions q;
    q.quantizeRangedFloats = true;
    WideRange w0;
    WideRange w1{123.456};
    WideRange out = w0;
    CYKIVE_CHECK(ctx, DeltaCodec::applyDeltaBytes(out, DeltaCodec::encodeDelta(w0, w1, q).value(), q).isOk());
    CYKIVE_CHECK_EQ(ctx, out.x, w1.x);
}

// ---- Bit-level deltas of strings, containers, optionals, variants and pointers -------------
struct RichLeaf {
    int32_t a = 0;
    std::string s;
};
struct RichState {
    std::string name;
    std::vector<uint8_t> blob;
    std::map<std::string, int32_t> stats;
    std::optional<RichLeaf> buff;
    std::variant<std::monostate, int32_t, RichLeaf> mode;
    std::unique_ptr<RichLeaf> owned;
    std::vector<RichLeaf> items;
};
} // namespace

namespace cykive {
template <>
struct TypeSchema<RichLeaf> {
    static constexpr std::string_view kTypeName = "delta.RichLeaf";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("a", &RichLeaf::a);
        s.template field<2>("s", &RichLeaf::s);
    }
};
template <>
struct TypeSchema<RichState> {
    static constexpr std::string_view kTypeName = "delta.RichState";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("name", &RichState::name);
        s.template field<2>("blob", &RichState::blob);
        s.template field<3>("stats", &RichState::stats);
        s.template field<4>("buff", &RichState::buff);
        s.template field<5>("mode", &RichState::mode);
        s.template field<6>("owned", &RichState::owned);
        s.template field<7>("items", &RichState::items);
    }
};
} // namespace cykive

namespace {

RichState makeRich() {
    RichState r;
    r.name = "Player_Number_01_of_the_Blue_Team";
    r.blob.assign(200, 7);
    for (int i = 0; i < 20; ++i) r.stats["stat" + std::to_string(i)] = i * 10;
    r.buff = RichLeaf{3, "haste"};
    r.mode = RichLeaf{1, "patrol"};
    r.owned = std::make_unique<RichLeaf>(RichLeaf{9, "sword"});
    for (int i = 0; i < 10; ++i) r.items.push_back(RichLeaf{i, "item" + std::to_string(i)});
    return r;
}

RichState cloneRich(const RichState& r) {
    RichState c;
    c.name = r.name;
    c.blob = r.blob;
    c.stats = r.stats;
    c.buff = r.buff;
    c.mode = r.mode;
    if (r.owned) c.owned = std::make_unique<RichLeaf>(*r.owned);
    c.items = r.items;
    return c;
}

bool sameRich(const RichState& a, const RichState& b) {
    return DeltaCodec::equals(a, b);
}

size_t deltaSize(const RichState& base, const RichState& next, test::TestContext& ctx) {
    auto d = DeltaCodec::encodeDelta(base, next);
    CYKIVE_CHECK(ctx, d.isOk());
    RichState t = cloneRich(base);
    CYKIVE_CHECK(ctx, DeltaCodec::applyDeltaBytes(t, d.value()).isOk());
    CYKIVE_CHECK(ctx, sameRich(t, next));
    return d.value().size();
}

void testBitLevelContainerDeltas(test::TestContext& ctx) {
    const RichState base = makeRich();

    RichState renamed = cloneRich(base); // one character edited in a 33-byte string
    renamed.name[15] = '2';
    CYKIVE_CHECK(ctx, deltaSize(base, renamed, ctx) <= 11);

    RichState blobEdit = cloneRich(base); // 2 bytes changed inside a 200-byte buffer
    blobEdit.blob[100] = 1;
    blobEdit.blob[101] = 2;
    CYKIVE_CHECK(ctx, deltaSize(base, blobEdit, ctx) <= 13);

    RichState statEdit = cloneRich(base); // one map value out of 20
    statEdit.stats["stat7"] += 5;
    CYKIVE_CHECK(ctx, deltaSize(base, statEdit, ctx) <= 16);

    RichState mapChurn = cloneRich(base); // removal + insertion
    mapChurn.stats.erase("stat3");
    mapChurn.stats["fresh"] = 42;
    (void)deltaSize(base, mapChurn, ctx);

    RichState variantEdit = cloneRich(base); // same alternative, nested field change
    std::get<RichLeaf>(variantEdit.mode).a = 2;
    CYKIVE_CHECK(ctx, deltaSize(base, variantEdit, ctx) <= 8);
    RichState variantSwitch = cloneRich(base); // different alternative
    variantSwitch.mode = int32_t{77};
    (void)deltaSize(base, variantSwitch, ctx);
    RichState variantNone = cloneRich(base);
    variantNone.mode = std::monostate{};
    (void)deltaSize(base, variantNone, ctx);

    RichState ptrEdit = cloneRich(base); // pointee field change
    ptrEdit.owned->a = 10;
    CYKIVE_CHECK(ctx, deltaSize(base, ptrEdit, ctx) <= 8);
    RichState ptrReset = cloneRich(base);
    ptrReset.owned.reset();
    (void)deltaSize(base, ptrReset, ctx);
    (void)deltaSize(ptrReset, base, ctx); // null -> value

    RichState optEdit = cloneRich(base);
    optEdit.buff->s = "hasty";
    CYKIVE_CHECK(ctx, deltaSize(base, optEdit, ctx) <= 12);
    RichState optReset = cloneRich(base);
    optReset.buff.reset();
    (void)deltaSize(base, optReset, ctx);
    (void)deltaSize(optReset, base, ctx);

    RichState appended = cloneRich(base); // vector grows by one element
    appended.items.push_back(RichLeaf{99, "new"});
    CYKIVE_CHECK(ctx, deltaSize(base, appended, ctx) <= 16);
    RichState shrunk = cloneRich(base);
    shrunk.items.resize(4);
    (void)deltaSize(base, shrunk, ctx);

    // A receiver whose baseline differs gets DeltaIncompatible, not silently wrong data.
    auto d = DeltaCodec::encodeDelta(base, renamed).value();
    RichState other = cloneRich(base);
    other.name = "short";
    CYKIVE_CHECK_EQ(ctx, DeltaCodec::applyDeltaBytes(other, d).code, ErrorCode::DeltaIncompatible);
    auto dm = DeltaCodec::encodeDelta(base, mapChurn).value();
    RichState otherMap = cloneRich(base);
    otherMap.stats.erase("stat3");
    CYKIVE_CHECK_EQ(ctx, DeltaCodec::applyDeltaBytes(otherMap, dm).code, ErrorCode::DeltaIncompatible);
}

} // namespace

int main() {
    cykive::test::TestContext ctx;
    testBitPackingAndQuantization(ctx);
    testSmallestThreeQuaternions(ctx);
    testChainedDeltasAndPrefabOverrides(ctx);
    testCompactNetcodeDeltas(ctx);
    testDeltaReviewRegressions(ctx);
    testBitLevelContainerDeltas(ctx);
    return ctx.summary("BitStreamDeltaRegression");
}
