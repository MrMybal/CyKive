#include "cykive/CyKive.h"
#include "TestHarness.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <map>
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

} // namespace

int main() {
    cykive::test::TestContext ctx;
    testBitPackingAndQuantization(ctx);
    testSmallestThreeQuaternions(ctx);
    testChainedDeltasAndPrefabOverrides(ctx);
    return ctx.summary("BitStreamDeltaRegression");
}
