#include "cykive/CyKive.h"
#include "TestHarness.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace {

using namespace cykive;

struct Float3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    bool operator==(const Float3&) const = default;
};

struct Double3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    bool operator==(const Double3&) const = default;
};

struct Quat {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

struct SectorCoord {
    int32_t sx = 0;
    int32_t sy = 0;
    int32_t sz = 0;
    bool operator==(const SectorCoord&) const = default;
};

// Historical Transform v1: flat floats + Euler angles in degrees.
struct TransformV1 {
    float px = 0.0f;
    float py = 0.0f;
    float pz = 0.0f;
    float yawDeg = 0.0f;
    float pitchDeg = 0.0f;
    float rollDeg = 0.0f;
};

// Historical Transform v2: Float3 position + Quat rotation + uniform scale.
struct TransformV2 {
    Float3 position{};
    Quat rotation{};
    float uniformScale = 1.0f;
};

// Historical Transform v3: Double3 LWC position + Quat rotation + non-uniform Float3 scale.
struct TransformV3 {
    Double3 position{};
    Quat rotation{};
    Float3 scale{1.0f, 1.0f, 1.0f};
};

// Current Transform v4: LWC Double3 local position + SectorCoord + Quat + Float3 scale + label.
struct TransformV4 {
    Double3 position{};
    Quat rotation{};
    Float3 scale{1.0f, 1.0f, 1.0f};
    SectorCoord sector{};
    std::string label = "Entity";
};

// Nested independently versioned container: WorldChunk (v1) holds Transform (v1 in old file, v4 in runtime).
struct WorldChunkOld {
    std::string chunkName;
    std::vector<TransformV1> entities;
};

struct WorldChunkCurrent {
    std::string chunkName;
    std::vector<TransformV4> entities;
};

// Forward-compat v2 with UnknownFieldsBag reading v4.
struct TransformV2WithBag {
    Float3 position{};
    Quat rotation{};
    float uniformScale = 1.0f;
    UnknownFieldsBag unknown;
};

// Self-describing document test struct.
struct SelfDescribingScene {
    std::string sceneName;
    uint32_t tick = 0;
    TransformV4 rootTransform{};
    std::vector<float> heightMap;
};

Quat eulerDegToQuat(float yawDeg, float pitchDeg, float rollDeg) {
    constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
    const double cy = std::cos(static_cast<double>(yawDeg) * kDegToRad * 0.5);
    const double sy = std::sin(static_cast<double>(yawDeg) * kDegToRad * 0.5);
    const double cp = std::cos(static_cast<double>(pitchDeg) * kDegToRad * 0.5);
    const double sp = std::sin(static_cast<double>(pitchDeg) * kDegToRad * 0.5);
    const double cr = std::cos(static_cast<double>(rollDeg) * kDegToRad * 0.5);
    const double sr = std::sin(static_cast<double>(rollDeg) * kDegToRad * 0.5);

    Quat q;
    q.w = static_cast<float>(cr * cp * cy + sr * sp * sy);
    q.x = static_cast<float>(sr * cp * cy - cr * sp * sy);
    q.y = static_cast<float>(cr * sp * cy + sr * cp * sy);
    q.z = static_cast<float>(cr * cp * sy - sr * sp * cy);
    return q;
}

} // namespace

namespace cykive {

template <>
struct TypeSchema<Float3> {
    static constexpr std::string_view kTypeName = "cyngine.Float3";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("x", &Float3::x);
        s.template field<2>("y", &Float3::y);
        s.template field<3>("z", &Float3::z);
    }
};

template <>
struct TypeSchema<Double3> {
    static constexpr std::string_view kTypeName = "cyngine.Double3";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("x", &Double3::x);
        s.template field<2>("y", &Double3::y);
        s.template field<3>("z", &Double3::z);
    }
};

template <>
struct TypeSchema<Quat> {
    static constexpr std::string_view kTypeName = "cyngine.Quat";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("x", &Quat::x);
        s.template field<2>("y", &Quat::y);
        s.template field<3>("z", &Quat::z);
        s.template field<4>("w", &Quat::w).defaultValue(1.0f);
    }
};

template <>
struct TypeSchema<SectorCoord> {
    static constexpr std::string_view kTypeName = "cyngine.SectorCoord";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("sx", &SectorCoord::sx);
        s.template field<2>("sy", &SectorCoord::sy);
        s.template field<3>("sz", &SectorCoord::sz);
    }
};

template <>
struct TypeSchema<TransformV1> {
    static constexpr std::string_view kTypeName = "cyngine.Transform";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("px", &TransformV1::px);
        s.template field<2>("py", &TransformV1::py);
        s.template field<3>("pz", &TransformV1::pz);
        s.template field<4>("yawDeg", &TransformV1::yawDeg);
        s.template field<5>("pitchDeg", &TransformV1::pitchDeg);
        s.template field<6>("rollDeg", &TransformV1::rollDeg);
    }
};

template <>
struct TypeSchema<TransformV2> {
    static constexpr std::string_view kTypeName = "cyngine.Transform";
    static constexpr SchemaVersion kVersion = 2;
    static void describe(auto& s) {
        s.template field<10>("position", &TransformV2::position);
        s.template field<11>("rotation", &TransformV2::rotation);
        s.template field<12>("uniformScale", &TransformV2::uniformScale).defaultValue(1.0f);
    }
};

template <>
struct TypeSchema<TransformV3> {
    static constexpr std::string_view kTypeName = "cyngine.Transform";
    static constexpr SchemaVersion kVersion = 3;
    static void describe(auto& s) {
        s.template field<10>("position", &TransformV3::position);
        s.template field<11>("rotation", &TransformV3::rotation);
        s.template field<13>("scale", &TransformV3::scale).defaultValue(Float3{1.0f, 1.0f, 1.0f});
    }
};

template <>
struct TypeSchema<TransformV4> {
    static constexpr std::string_view kTypeName = "cyngine.Transform";
    static constexpr SchemaVersion kVersion = 4;
    static void describe(auto& s) {
        s.template field<10>("position", &TransformV4::position);
        s.template field<11>("rotation", &TransformV4::rotation);
        s.template field<13>("scale", &TransformV4::scale).defaultValue(Float3{1.0f, 1.0f, 1.0f});
        s.template field<14>("sector", &TransformV4::sector);
        s.template field<15>("label", &TransformV4::label).defaultValue(std::string("Entity"));
    }
};

template <>
struct TypeSchema<TransformV2WithBag> {
    static constexpr std::string_view kTypeName = "cyngine.Transform";
    static constexpr SchemaVersion kVersion = 2;
    static void describe(auto& s) {
        s.template field<10>("position", &TransformV2WithBag::position);
        s.template field<11>("rotation", &TransformV2WithBag::rotation);
        s.template field<12>("uniformScale", &TransformV2WithBag::uniformScale).defaultValue(1.0f);
        s.unknownFields(&TransformV2WithBag::unknown);
    }
};

template <>
struct TypeSchema<WorldChunkOld> {
    static constexpr std::string_view kTypeName = "cyngine.WorldChunk";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("chunkName", &WorldChunkOld::chunkName);
        s.template field<2>("entities", &WorldChunkOld::entities);
    }
};

template <>
struct TypeSchema<WorldChunkCurrent> {
    static constexpr std::string_view kTypeName = "cyngine.WorldChunk";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("chunkName", &WorldChunkCurrent::chunkName);
        s.template field<2>("entities", &WorldChunkCurrent::entities);
    }
};

template <>
struct TypeSchema<SelfDescribingScene> {
    static constexpr std::string_view kTypeName = "cyngine.SelfDescribingScene";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("sceneName", &SelfDescribingScene::sceneName);
        s.template field<2>("tick", &SelfDescribingScene::tick);
        s.template field<3>("rootTransform", &SelfDescribingScene::rootTransform);
        s.template field<4>("heightMap", &SelfDescribingScene::heightMap);
    }
};

} // namespace cykive

namespace {

MigrationRegistry buildTransformMigrations() {
    MigrationRegistry reg;
    (void)reg.addMigration<TransformV1, TransformV2>([](const TransformV1& v1, TransformV2& v2) {
        v2.position = Float3{v1.px, v1.py, v1.pz};
        v2.rotation = eulerDegToQuat(v1.yawDeg, v1.pitchDeg, v1.rollDeg);
        v2.uniformScale = 1.0f;
    });
    (void)reg.addMigration<TransformV2, TransformV3>([](const TransformV2& v2, TransformV3& v3) {
        v3.position = Double3{
            static_cast<double>(v2.position.x),
            static_cast<double>(v2.position.y),
            static_cast<double>(v2.position.z)};
        v3.rotation = v2.rotation;
        v3.scale = Float3{v2.uniformScale, v2.uniformScale, v2.uniformScale};
    });
    (void)reg.addMigration<TransformV3, TransformV4>([](const TransformV3& v3, TransformV4& v4) {
        constexpr double kSectorSize = 1024.0;
        v4.sector.sx = static_cast<int32_t>(std::floor(v3.position.x / kSectorSize));
        v4.sector.sy = static_cast<int32_t>(std::floor(v3.position.y / kSectorSize));
        v4.sector.sz = static_cast<int32_t>(std::floor(v3.position.z / kSectorSize));
        v4.position.x = v3.position.x - static_cast<double>(v4.sector.sx) * kSectorSize;
        v4.position.y = v3.position.y - static_cast<double>(v4.sector.sy) * kSectorSize;
        v4.position.z = v3.position.z - static_cast<double>(v4.sector.sz) * kSectorSize;
        v4.rotation = v3.rotation;
        v4.scale = v3.scale;
        v4.label = "MigratedEntity";
    });
    return reg;
}

// ============================================================================
// FROZEN HISTORICAL BINARY FIXTURES (.cykive v1, v2, v3)
// Never regenerate casually: these raw hex bytes prove long-term eternal
// backward compatibility from historical files directly to TransformV4.
// ============================================================================
static constexpr uint8_t kFixtureTransformV1[85] = {
    0x43, 0x59, 0x4B, 0x49, 0x56, 0x45, 0x00, 0x01, 0x0C, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0xB1, 0x42, 0x6F, 0x4E, 0xF4, 0x29, 0xEB, 0x76,
    0x2D, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xDE, 0xCF, 0xAE, 0xD4,
    0x99, 0x43, 0x62, 0xEE, 0x2C, 0x01, 0x06, 0x01, 0x00, 0x02, 0x00, 0xC0,
    0x00, 0x45, 0x02, 0x00, 0x02, 0x00, 0x00, 0x48, 0x41, 0x03, 0x00, 0x02,
    0x00, 0x00, 0x00, 0xC4, 0x04, 0x00, 0x02, 0x00, 0x00, 0xB4, 0x42, 0x05,
    0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x06, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x00
};

static constexpr uint8_t kFixtureTransformV2[111] = {
    0x43, 0x59, 0x4B, 0x49, 0x56, 0x45, 0x00, 0x01, 0x0C, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x00, 0x00, 0xB1, 0x42, 0x6F, 0x4E, 0xF4, 0x29, 0xEB, 0x76,
    0x47, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x50, 0x4E, 0x35, 0x3B,
    0x2E, 0x06, 0x4D, 0xA5, 0x46, 0x02, 0x03, 0x0A, 0x00, 0x05, 0x17, 0x01,
    0x03, 0x01, 0x00, 0x02, 0x00, 0x40, 0x83, 0x44, 0x02, 0x00, 0x02, 0x00,
    0x00, 0xA0, 0xC1, 0x03, 0x00, 0x02, 0x00, 0x30, 0x40, 0x45, 0x0B, 0x00,
    0x05, 0x1E, 0x01, 0x04, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x02, 0x15, 0xEF, 0xC3, 0x3E, 0x03, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x00, 0x04, 0x00, 0x02, 0x5E, 0x83, 0x6C, 0x3F, 0x0C, 0x00, 0x02, 0x00,
    0x00, 0x20, 0x40
};

static constexpr uint8_t kFixtureTransformV3[143] = {
    0x43, 0x59, 0x4B, 0x49, 0x56, 0x45, 0x00, 0x01, 0x0C, 0x00, 0x00, 0x00,
    0x03, 0x00, 0x00, 0x00, 0xB1, 0x42, 0x6F, 0x4E, 0xF4, 0x29, 0xEB, 0x76,
    0x67, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xB3, 0x9D, 0x9F, 0x32,
    0x33, 0x3F, 0xFF, 0x66, 0x66, 0x03, 0x03, 0x0A, 0x00, 0x05, 0x23, 0x01,
    0x03, 0x01, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x40, 0x04, 0xB0, 0x40,
    0x02, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x90, 0xC0, 0x0B, 0x00,
    0x05, 0x1E, 0x01, 0x04, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x02,
    0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x00, 0x04, 0x00, 0x02, 0x00, 0x00, 0x80, 0x3F, 0x0D, 0x00, 0x05, 0x17,
    0x01, 0x03, 0x01, 0x00, 0x02, 0x00, 0x00, 0x80, 0x3F, 0x02, 0x00, 0x02,
    0x00, 0x00, 0x00, 0x40, 0x03, 0x00, 0x02, 0x00, 0x00, 0x40, 0x40
};

void testFrozenBinaryFixtures(test::TestContext& ctx) {
    MigrationRegistry migrations = buildTransformMigrations();
    ReadOptions opts;
    opts.migrations = &migrations;

    // 1) Migrate frozen v1 hex bytes -> v2 -> v3 -> v4.
    auto r1 = BinaryReader::readDocument<TransformV4>(kFixtureTransformV1, opts);
    CYKIVE_CHECK(ctx, r1.isOk());
    if (r1) {
        const auto& t = r1.value();
        // Original v1: pos=(2060, 12.5, -512), yaw=90 deg -> sector=(2, 0, -1), local=(12, 12.5, 512)
        CYKIVE_CHECK_EQ(ctx, t.sector.sx, 2);
        CYKIVE_CHECK_EQ(ctx, t.sector.sy, 0);
        CYKIVE_CHECK_EQ(ctx, t.sector.sz, -1);
        CYKIVE_CHECK(ctx, std::abs(t.position.x - 12.0) < 1e-6);
        CYKIVE_CHECK(ctx, std::abs(t.position.y - 12.5) < 1e-6);
        CYKIVE_CHECK(ctx, std::abs(t.position.z - 512.0) < 1e-6);
        CYKIVE_CHECK(ctx, std::abs(t.rotation.z - 0.70710678f) < 1e-5f);
        CYKIVE_CHECK(ctx, std::abs(t.rotation.w - 0.70710678f) < 1e-5f);
        CYKIVE_CHECK(ctx, (t.scale == Float3{1.0f, 1.0f, 1.0f}));
        CYKIVE_CHECK_EQ(ctx, t.label, std::string("MigratedEntity"));
    }

    // 2) Migrate frozen v2 hex bytes -> v3 -> v4.
    auto r2 = BinaryReader::readDocument<TransformV4>(kFixtureTransformV2, opts);
    CYKIVE_CHECK(ctx, r2.isOk());
    if (r2) {
        const auto& t = r2.value();
        // Original v2: pos=(1050, -20, 3075), uniformScale=2.5 -> sector=(1, -1, 3), local=(26, 1004, 3)
        CYKIVE_CHECK_EQ(ctx, t.sector.sx, 1);
        CYKIVE_CHECK_EQ(ctx, t.sector.sy, -1);
        CYKIVE_CHECK_EQ(ctx, t.sector.sz, 3);
        CYKIVE_CHECK(ctx, std::abs(t.position.x - 26.0) < 1e-6);
        CYKIVE_CHECK(ctx, std::abs(t.position.y - 1004.0) < 1e-6);
        CYKIVE_CHECK(ctx, std::abs(t.position.z - 3.0) < 1e-6);
        CYKIVE_CHECK(ctx, (t.scale == Float3{2.5f, 2.5f, 2.5f}));
    }

    // 3) Migrate frozen v3 hex bytes -> v4.
    auto r3 = BinaryReader::readDocument<TransformV4>(kFixtureTransformV3, opts);
    CYKIVE_CHECK(ctx, r3.isOk());
    if (r3) {
        const auto& t = r3.value();
        // Original v3: pos=(4100.25, 0, -1025.5), scale=(1,2,3) -> sector=(4, 0, -2), local=(4.25, 0, 1022.5)
        CYKIVE_CHECK_EQ(ctx, t.sector.sx, 4);
        CYKIVE_CHECK_EQ(ctx, t.sector.sy, 0);
        CYKIVE_CHECK_EQ(ctx, t.sector.sz, -2);
        CYKIVE_CHECK(ctx, std::abs(t.position.x - 4.25) < 1e-9);
        CYKIVE_CHECK(ctx, std::abs(t.position.y - 0.0) < 1e-9);
        CYKIVE_CHECK(ctx, std::abs(t.position.z - 1022.5) < 1e-9);
        CYKIVE_CHECK(ctx, (t.scale == Float3{1.0f, 2.0f, 3.0f}));
    }

    // 4) Prove wire-format bit-exact stability against the frozen fixtures.
    TransformV1 v1{2060.0f, 12.5f, -512.0f, 90.0f, 0.0f, 0.0f};
    TransformV2 v2{Float3{1050.0f, -20.0f, 3075.0f}, eulerDegToQuat(0.0f, 45.0f, 0.0f), 2.5f};
    TransformV3 v3{Double3{4100.25, 0.0, -1025.5}, Quat{0.0f, 0.0f, 0.0f, 1.0f}, Float3{1.0f, 2.0f, 3.0f}};
    auto b1 = BinaryWriter::writeDocument(v1).value();
    auto b2 = BinaryWriter::writeDocument(v2).value();
    auto b3 = BinaryWriter::writeDocument(v3).value();
    CYKIVE_CHECK_EQ(ctx, b1.size(), sizeof(kFixtureTransformV1));
    CYKIVE_CHECK(ctx, std::memcmp(b1.data(), kFixtureTransformV1, sizeof(kFixtureTransformV1)) == 0);
    CYKIVE_CHECK_EQ(ctx, b2.size(), sizeof(kFixtureTransformV2));
    CYKIVE_CHECK(ctx, std::memcmp(b2.data(), kFixtureTransformV2, sizeof(kFixtureTransformV2)) == 0);
    CYKIVE_CHECK_EQ(ctx, b3.size(), sizeof(kFixtureTransformV3));
    CYKIVE_CHECK(ctx, std::memcmp(b3.data(), kFixtureTransformV3, sizeof(kFixtureTransformV3)) == 0);
}

void testMigrationGraphValidation(test::TestContext& ctx) {
    // Valid v1 -> v2 -> v3 -> v4 graph.
    MigrationRegistry valid = buildTransformMigrations();
    CYKIVE_CHECK(ctx, valid.validate().isOk());

    // Cycle detection: v1 -> v2 -> v1.
    MigrationRegistry cyclic;
    (void)cyclic.addMigration<TransformV1, TransformV2>([](const TransformV1&, TransformV2&) {});
    (void)cyclic.addMigration<TransformV2, TransformV1>([](const TransformV2&, TransformV1&) {});
    CYKIVE_CHECK_EQ(ctx, cyclic.validate().code, ErrorCode::MigrationCycleDetected);

    // Gap detection: v1 -> v2 and v3 -> v4 (missing v2 -> v3).
    MigrationRegistry gapped;
    (void)gapped.addMigration<TransformV1, TransformV2>([](const TransformV1&, TransformV2&) {});
    (void)gapped.addMigration<TransformV3, TransformV4>([](const TransformV3&, TransformV4&) {});
    CYKIVE_CHECK_EQ(ctx, gapped.validate().code, ErrorCode::MigrationGapDetected);
}

void testNestedIndependentVersioning(test::TestContext& ctx) {
    WorldChunkOld oldChunk;
    oldChunk.chunkName = "SectorAlpha";
    oldChunk.entities.push_back(TransformV1{2060.0f, 12.5f, -512.0f, 90.0f, 0.0f, 0.0f});
    oldChunk.entities.push_back(TransformV1{10.0f, 20.0f, 30.0f, 0.0f, 0.0f, 0.0f});

    auto bytes = BinaryWriter::writeDocument(oldChunk);
    CYKIVE_CHECK(ctx, bytes.isOk());

    MigrationRegistry migrations = buildTransformMigrations();
    ReadOptions opts;
    opts.migrations = &migrations;

    auto currentRes = BinaryReader::readDocument<WorldChunkCurrent>(bytes.value(), opts);
    CYKIVE_CHECK(ctx, currentRes.isOk());
    if (currentRes) {
        const auto& c = currentRes.value();
        CYKIVE_CHECK_EQ(ctx, c.chunkName, std::string("SectorAlpha"));
        CYKIVE_CHECK_EQ(ctx, c.entities.size(), size_t(2));
        CYKIVE_CHECK_EQ(ctx, c.entities[0].sector.sx, 2);
        CYKIVE_CHECK(ctx, std::abs(c.entities[0].position.x - 12.0) < 1e-6);
        CYKIVE_CHECK_EQ(ctx, c.entities[0].label, std::string("MigratedEntity"));
        CYKIVE_CHECK_EQ(ctx, c.entities[1].sector.sx, 0);
        CYKIVE_CHECK(ctx, std::abs(c.entities[1].position.z - 30.0) < 1e-6);
    }
}

void testForwardCompatRoundTrip(test::TestContext& ctx) {
    TransformV4 v4;
    v4.position = Double3{12.5, 34.25, -56.75};
    v4.rotation = Quat{0.0f, 0.70710678f, 0.0f, 0.70710678f};
    v4.scale = Float3{1.5f, 2.5f, 3.5f};
    v4.sector = SectorCoord{4, -2, 9};
    v4.label = "PreservedV4Label";

    auto v4Bytes = BinaryWriter::writeDocument(v4);
    CYKIVE_CHECK(ctx, v4Bytes.isOk());

    // Old v2 reader (no migration registry) reads v4 and stores unknown fields (13, 14, 15) in bag.
    auto v2Loaded = BinaryReader::readDocument<TransformV2WithBag>(v4Bytes.value());
    CYKIVE_CHECK(ctx, v2Loaded.isOk());
    if (v2Loaded) {
        CYKIVE_CHECK_EQ(ctx, v2Loaded.value().unknown.size(), size_t(3));
        auto resaved = BinaryWriter::writeDocument(v2Loaded.value());
        CYKIVE_CHECK(ctx, resaved.isOk());

        // Newer v4 reader reads back the re-saved file without migrations and recovers v4-only fields!
        auto v4Recovered = BinaryReader::readDocument<TransformV4>(resaved.value());
        CYKIVE_CHECK(ctx, v4Recovered.isOk());
        if (v4Recovered) {
            CYKIVE_CHECK(ctx, v4Recovered.value().scale == v4.scale);
            CYKIVE_CHECK(ctx, v4Recovered.value().sector == v4.sector);
            CYKIVE_CHECK_EQ(ctx, v4Recovered.value().label, v4.label);
        }
    }
}

void testSelfDescribingAndDiff(test::TestContext& ctx) {
    SelfDescribingScene s1;
    s1.sceneName = "ArenaLevel";
    s1.tick = 100;
    s1.rootTransform.position = Double3{1.0, 2.0, 3.0};
    s1.rootTransform.sector = SectorCoord{0, 0, 0};
    s1.rootTransform.label = "Origin";
    s1.heightMap = {0.0f, 1.5f, 3.0f, 4.5f};

    SelfDescribingScene s2 = s1;
    s2.tick = 105;
    s2.rootTransform.label = "ShiftedOrigin";
    s2.rootTransform.sector.sx = 3;

    WriteOptions wOpts;
    wOpts.embedSchema = true;
    auto b1 = BinaryWriter::writeDocument(s1, wOpts);
    auto b2 = BinaryWriter::writeDocument(s2, wOpts);
    CYKIVE_CHECK(ctx, b1.isOk());
    CYKIVE_CHECK(ctx, b2.isOk());

    // Inspect purely with DynamicDocument (zero C++ struct knowledge!).
    auto d1 = DynamicDocument::readFromBytes(b1.value());
    auto d2 = DynamicDocument::readFromBytes(b2.value());
    CYKIVE_CHECK(ctx, d1.isOk());
    CYKIVE_CHECK(ctx, d2.isOk());
    if (!d1 || !d2) return;

    CYKIVE_CHECK(ctx, !d1.value().schema.empty());
    CYKIVE_CHECK(ctx, d1.value().schema.findTypeByName("cyngine.SelfDescribingScene") != nullptr);
    CYKIVE_CHECK(ctx, d1.value().schema.findTypeByName("cyngine.Transform") != nullptr);

    const std::string summary = d1.value().dumpSummary();
    CYKIVE_CHECK(ctx, summary.find("ArenaLevel") != std::string::npos);
    CYKIVE_CHECK(ctx, summary.find("rootTransform") != std::string::npos);

    // Semantic diff by field path!
    const auto diffs = DynamicDocument::diff(d1.value(), d2.value());
    CYKIVE_CHECK_EQ(ctx, diffs.size(), size_t(3));
    bool foundTick = false, foundLabel = false, foundSx = false;
    for (const auto& d : diffs) {
        if (d.path == "tick") foundTick = true;
        if (d.path == "rootTransform.label") foundLabel = true;
        if (d.path == "rootTransform.sector.sx") foundSx = true;
    }
    CYKIVE_CHECK(ctx, foundTick);
    CYKIVE_CHECK(ctx, foundLabel);
    CYKIVE_CHECK(ctx, foundSx);

    // DynamicDocument round-trip back to binary -> readable by typed C++ BinaryReader!
    auto reencoded = d1.value().writeToBytes(wOpts);
    CYKIVE_CHECK(ctx, reencoded.isOk());
    auto typedReload = BinaryReader::readDocument<SelfDescribingScene>(reencoded.value());
    CYKIVE_CHECK(ctx, typedReload.isOk());
    if (typedReload) {
        CYKIVE_CHECK_EQ(ctx, typedReload.value().sceneName, s1.sceneName);
        CYKIVE_CHECK_EQ(ctx, typedReload.value().tick, s1.tick);
        CYKIVE_CHECK(ctx, typedReload.value().heightMap == s1.heightMap);
        CYKIVE_CHECK_EQ(ctx, typedReload.value().rootTransform.label, s1.rootTransform.label);
    }
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Audit regressions: DynamicDocument reader/writer validation, UnknownFieldsBag complexity.
// ---------------------------------------------------------------------------------------------
namespace {

std::shared_ptr<DynamicNode> makeUIntNode(uint64_t v) {
    auto n = std::make_shared<DynamicNode>();
    n->wireType = WireType::VarIntUnsigned;
    n->payload = v;
    return n;
}

std::shared_ptr<DynamicNode> makeStructNode(TypeId typeId, SchemaVersion ver, std::vector<DynamicField> fields) {
    auto n = std::make_shared<DynamicNode>();
    n->wireType = WireType::Struct;
    DynamicStructData sd;
    sd.typeId = typeId;
    sd.schemaVersion = ver;
    sd.fields = std::move(fields);
    n->payload = std::move(sd);
    return n;
}

// Writes `doc` without checksum, replaces the first occurrence of `pattern` by `replacement`
// (same length) and returns the tampered file, or an empty vector if the pattern is missing.
std::vector<uint8_t> writeAndPatch(
    const DynamicDocument& doc,
    const std::vector<uint8_t>& pattern,
    const std::vector<uint8_t>& replacement) {
    WriteOptions wo;
    wo.computeChecksum = false;
    auto bytes = doc.writeToBytes(wo);
    if (!bytes.isOk()) {
        return {};
    }
    std::vector<uint8_t> out = bytes.value();
    auto it = std::search(out.begin(), out.end(), pattern.begin(), pattern.end());
    if (it == out.end()) {
        return {};
    }
    std::copy(replacement.begin(), replacement.end(), it);
    return out;
}

void testDynamicDocumentStrictReading(test::TestContext& ctx) {
    const TypeId rootId = 0x0BADF00D12345678ULL;

    // Duplicate FieldId in a struct body.
    {
        DynamicDocument doc;
        doc.root = makeStructNode(rootId, 7, {
            DynamicField{1, "a", makeUIntNode(5)},
            DynamicField{0x5A5A, "b", makeUIntNode(6)}});
        auto ok = doc.writeToBytes();
        CYKIVE_CHECK(ctx, ok.isOk() && DynamicDocument::readFromBytes(ok.value()).isOk());
        auto bad = writeAndPatch(doc, {0x5A, 0x5A, 0x00}, {0x01, 0x00, 0x00});
        CYKIVE_CHECK(ctx, !bad.empty());
        auto res = DynamicDocument::readFromBytes(bad);
        CYKIVE_CHECK(ctx, !res.isOk() && res.status().code == ErrorCode::InvalidFormat);
    }

    // Trailing bytes inside a struct body (fieldCount 2 -> 1 leaves the second field unread).
    {
        DynamicDocument doc;
        doc.root = makeStructNode(rootId, 7, {
            DynamicField{1, "a", makeUIntNode(5)},
            DynamicField{2, "b", makeUIntNode(6)}});
        auto bad = writeAndPatch(doc, {0x07, 0x02, 0x01, 0x00}, {0x07, 0x01, 0x01, 0x00});
        CYKIVE_CHECK(ctx, !bad.empty());
        auto res = DynamicDocument::readFromBytes(bad);
        CYKIVE_CHECK(ctx, !res.isOk() && res.status().code == ErrorCode::InvalidFormat);
    }

    // Trailing bytes inside a sequence body.
    {
        auto seqNode = std::make_shared<DynamicNode>();
        seqNode->wireType = WireType::Sequence;
        DynamicSequenceData seq;
        seq.elemWireType = WireType::VarIntUnsigned;
        seq.elements = {makeUIntNode(0x15), makeUIntNode(0x16)};
        seqNode->payload = std::move(seq);
        DynamicDocument doc;
        doc.root = makeStructNode(rootId, 7, {DynamicField{1, "s", seqNode}});
        auto bad = writeAndPatch(doc, {0x02, 0x00, 0x15, 0x16}, {0x01, 0x00, 0x15, 0x16});
        CYKIVE_CHECK(ctx, !bad.empty());
        auto res = DynamicDocument::readFromBytes(bad);
        CYKIVE_CHECK(ctx, !res.isOk() && res.status().code == ErrorCode::InvalidFormat);
    }

    // Trailing bytes inside a map body.
    {
        auto mapNode = std::make_shared<DynamicNode>();
        mapNode->wireType = WireType::Map;
        DynamicMapData md;
        md.keyWireType = WireType::VarIntUnsigned;
        md.valWireType = WireType::VarIntUnsigned;
        md.entries = {DynamicMapEntry{makeUIntNode(0x21), makeUIntNode(0x31)},
                      DynamicMapEntry{makeUIntNode(0x22), makeUIntNode(0x32)}};
        mapNode->payload = std::move(md);
        DynamicDocument doc;
        doc.root = makeStructNode(rootId, 7, {DynamicField{1, "m", mapNode}});
        auto bad = writeAndPatch(doc, {0x02, 0x00, 0x00, 0x21, 0x31}, {0x01, 0x00, 0x00, 0x21, 0x31});
        CYKIVE_CHECK(ctx, !bad.empty());
        auto res = DynamicDocument::readFromBytes(bad);
        CYKIVE_CHECK(ctx, !res.isOk() && res.status().code == ErrorCode::InvalidFormat);
    }

    // Trailing bytes inside a variant body (concreteTypeId zeroed, inner value left behind).
    {
        auto varNode = std::make_shared<DynamicNode>();
        varNode->wireType = WireType::Variant;
        DynamicVariantData vd;
        vd.concreteTypeId = 0x1122334455667788ULL;
        vd.innerWireType = WireType::VarIntUnsigned;
        vd.value = makeUIntNode(3);
        varNode->payload = std::move(vd);
        DynamicDocument doc;
        doc.root = makeStructNode(rootId, 7, {DynamicField{1, "v", varNode}});
        auto bad = writeAndPatch(
            doc,
            {0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11},
            {0, 0, 0, 0, 0, 0, 0, 0});
        CYKIVE_CHECK(ctx, !bad.empty());
        auto res = DynamicDocument::readFromBytes(bad);
        CYKIVE_CHECK(ctx, !res.isOk() && res.status().code == ErrorCode::InvalidFormat);
    }

    // Invalid ValueKind in an embedded schema table.
    {
        SchemaTable table;
        SchemaTypeEntry te;
        te.typeId = rootId;
        te.typeName = "regress.Root";
        SchemaFieldEntry fe;
        fe.id = 0x4B4B;
        fe.name = "x";
        fe.wireType = WireType::VarIntUnsigned;
        fe.valueKind = ValueKind::UInt32;
        te.fields.push_back(fe);
        table.types.push_back(te);
        std::vector<uint8_t> enc = table.encode();
        CYKIVE_CHECK(ctx, SchemaTable::decode(enc).isOk());
        const std::vector<uint8_t> pattern{0x4B, 0x4B, 0x00, static_cast<uint8_t>(ValueKind::UInt32)};
        auto it = std::search(enc.begin(), enc.end(), pattern.begin(), pattern.end());
        CYKIVE_CHECK(ctx, it != enc.end());
        if (it != enc.end()) {
            *(it + 3) = 0xEE;
            auto res = SchemaTable::decode(enc);
            CYKIVE_CHECK(ctx, !res.isOk() && res.status().code == ErrorCode::InvalidFormat);
        }
        std::vector<uint8_t> trailing = table.encode();
        trailing.push_back(0x00);
        CYKIVE_CHECK(ctx, !SchemaTable::decode(trailing).isOk());

        // A valid but mismatched schema hint (String on a VarInt) is dropped, not trusted.
        DynamicDocument doc;
        table.types[0].fields[0].valueKind = ValueKind::String;
        doc.schema = table;
        doc.root = makeStructNode(rootId, 1, {DynamicField{0x4B4B, "x", makeUIntNode(9)}});
        auto bytes = doc.writeToBytes();
        CYKIVE_CHECK(ctx, bytes.isOk());
        if (bytes.isOk()) {
            auto back = DynamicDocument::readFromBytes(bytes.value());
            CYKIVE_CHECK(ctx, back.isOk());
            if (back.isOk()) {
                const auto& sd = std::get<DynamicStructData>(back.value().root->payload);
                CYKIVE_CHECK(ctx, sd.fields.size() == 1 && sd.fields[0].value->valueKindHint == ValueKind::Null);
            }
        }
    }
}

void testDynamicDocumentWriterValidation(test::TestContext& ctx) {
    const TypeId rootId = 0x0BADF00D12345678ULL;
    const auto expectRejected = [&](std::shared_ptr<DynamicNode> child) {
        DynamicDocument doc;
        doc.root = makeStructNode(rootId, 1, {DynamicField{1, "f", std::move(child)}});
        auto res = doc.writeToBytes();
        CYKIVE_CHECK(ctx, !res.isOk() && res.status().code == ErrorCode::InvalidFormat);
    };

    // Sequence element wire type differs from elemWireType.
    {
        auto seqNode = std::make_shared<DynamicNode>();
        seqNode->wireType = WireType::Sequence;
        DynamicSequenceData seq;
        seq.elemWireType = WireType::Bytes;
        seq.elements = {makeUIntNode(1)};
        seqNode->payload = std::move(seq);
        expectRejected(seqNode);
    }
    // Map value wire type differs from valWireType.
    {
        auto mapNode = std::make_shared<DynamicNode>();
        mapNode->wireType = WireType::Map;
        DynamicMapData md;
        md.keyWireType = WireType::VarIntUnsigned;
        md.valWireType = WireType::Fixed64;
        md.entries = {DynamicMapEntry{makeUIntNode(1), makeUIntNode(2)}};
        mapNode->payload = std::move(md);
        expectRejected(mapNode);
    }
    // Optional inner wire type mismatch / engaged without value.
    {
        auto optNode = std::make_shared<DynamicNode>();
        optNode->wireType = WireType::Optional;
        DynamicOptionalData od;
        od.hasValue = true;
        od.innerWireType = WireType::VarIntSigned;
        od.value = makeUIntNode(1);
        optNode->payload = od;
        expectRejected(optNode);
        auto optEmpty = std::make_shared<DynamicNode>();
        optEmpty->wireType = WireType::Optional;
        od.value = nullptr;
        optEmpty->payload = od;
        expectRejected(optEmpty);
    }
    // Variant inner wire type mismatch.
    {
        auto varNode = std::make_shared<DynamicNode>();
        varNode->wireType = WireType::Variant;
        DynamicVariantData vd;
        vd.concreteTypeId = 42;
        vd.innerWireType = WireType::Struct;
        vd.value = makeUIntNode(1);
        varNode->payload = std::move(vd);
        expectRejected(varNode);
    }
    // Payload alternative does not match the wire type (used to throw std::bad_variant_access).
    {
        auto wrong = std::make_shared<DynamicNode>();
        wrong->wireType = WireType::VarIntUnsigned;
        wrong->payload = 1.5;
        expectRejected(wrong);
    }
    // Inconsistent ValueKind hint.
    {
        auto hinted = makeUIntNode(1);
        hinted->valueKindHint = ValueKind::String;
        expectRejected(hinted);
    }
    // Duplicate field ids are rejected instead of being written twice.
    {
        DynamicDocument doc;
        doc.root = makeStructNode(rootId, 1, {
            DynamicField{3, "a", makeUIntNode(1)},
            DynamicField{3, "b", makeUIntNode(2)}});
        auto res = doc.writeToBytes();
        CYKIVE_CHECK(ctx, !res.isOk() && res.status().code == ErrorCode::InvalidFormat);
    }
    // Null child.
    expectRejected(nullptr);
}

} // namespace

namespace {
struct RegressNamesDoc {
    std::string title;
    std::vector<std::string> names;
    std::map<std::string, std::string> tags;
};
} // namespace

namespace cykive {
template <>
struct TypeSchema<RegressNamesDoc> {
    static constexpr std::string_view kTypeName = "regress.NamesDoc";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("title", &RegressNamesDoc::title);
        s.template field<2>("names", &RegressNamesDoc::names);
        s.template field<3>("tags", &RegressNamesDoc::tags);
    }
};
} // namespace cykive

namespace {

void testDynamicJsonStringSequenceRoundTrip(test::TestContext& ctx) {
    // Sequence<std::string> elements / map keys carry no schema hint (base64 in JSON); the
    // conversion must still be exact in both directions.
    RegressNamesDoc scene;
    scene.title = "Seq\xC3\xA9";
    scene.names = {"alpha", "", "\xE2\x82\xAC"};
    scene.tags = {{"k1", "v1"}, {"k2", "v2"}};
    WriteOptions wo;
    wo.embedSchema = true;
    auto bin = BinaryWriter::writeDocument(scene, wo);
    CYKIVE_CHECK(ctx, bin.isOk());
    if (!bin.isOk()) {
        return;
    }
    auto json1 = convertDynamicBinaryToJson(bin.value());
    CYKIVE_CHECK(ctx, json1.isOk());
    if (!json1.isOk()) {
        return;
    }
    auto bin2 = convertDynamicJsonToBinary(json1.value(), {}, wo);
    CYKIVE_CHECK(ctx, bin2.isOk());
    if (!bin2.isOk()) {
        return;
    }
    auto json2 = convertDynamicBinaryToJson(bin2.value());
    CYKIVE_CHECK(ctx, json2.isOk() && json2.value() == json1.value());
    auto typed = BinaryReader::readDocument<RegressNamesDoc>(bin2.value());
    CYKIVE_CHECK(ctx, typed.isOk());
    if (typed.isOk()) {
        CYKIVE_CHECK(ctx, typed.value().title == scene.title);
        CYKIVE_CHECK(ctx, typed.value().names == scene.names);
        CYKIVE_CHECK(ctx, typed.value().tags == scene.tags);
    }
    // Same bytes as the typed writer produced.
    CYKIVE_CHECK(ctx, bin2.value() == bin.value());
}

void testUnknownFieldsBagScaling(test::TestContext& ctx) {
    // Direct API: descending ids (worst case for a sorted vector), then replacements.
    UnknownFieldsBag bag;
    constexpr uint32_t kCount = 65535;
    for (uint32_t i = kCount; i >= 1; --i) {
        UnknownField f;
        f.id = static_cast<FieldId>(i);
        f.wireType = WireType::VarIntUnsigned;
        f.rawPayload = {static_cast<uint8_t>(i & 0x7Fu)};
        bag.addOrReplace(std::move(f));
    }
    CYKIVE_CHECK_EQ(ctx, bag.size(), size_t{kCount});
    UnknownField replacement;
    replacement.id = 1234;
    replacement.wireType = WireType::VarIntUnsigned;
    replacement.rawPayload = {0x55};
    bag.addOrReplace(replacement);
    CYKIVE_CHECK_EQ(ctx, bag.size(), size_t{kCount});
    const UnknownField* found = bag.find(1234);
    CYKIVE_CHECK(ctx, found != nullptr && found->rawPayload == std::vector<uint8_t>{0x55});
    CYKIVE_CHECK(ctx, bag.find(kInvalidFieldId) == nullptr);
    // Insertion order is preserved (deterministic), sortDeterministic orders by id.
    CYKIVE_CHECK_EQ(ctx, bag.fields.front().id, FieldId{kCount});
    bag.sortDeterministic();
    CYKIVE_CHECK_EQ(ctx, bag.fields.front().id, FieldId{1});
    CYKIVE_CHECK(ctx, bag.find(1234) != nullptr && bag.find(1234)->rawPayload == std::vector<uint8_t>{0x55});

    // Direct edits of the public vector stay consistent with the index.
    bag.fields.pop_back();
    UnknownField last;
    last.id = static_cast<FieldId>(kCount);
    last.wireType = WireType::VarIntUnsigned;
    bag.addOrReplace(last);
    CYKIVE_CHECK_EQ(ctx, bag.size(), size_t{kCount});
    UnknownFieldsBag copy = bag;
    CYKIVE_CHECK(ctx, copy == bag);
    bag.clear();
    CYKIVE_CHECK(ctx, bag.empty() && bag.find(1) == nullptr);

    // Through the binary reader: a document with tens of thousands of unknown fields.
    std::vector<DynamicField> fields;
    constexpr uint32_t kUnknown = 40000;
    fields.reserve(kUnknown);
    for (uint32_t i = 0; i < kUnknown; ++i) {
        const FieldId id = static_cast<FieldId>(65535u - i);
        fields.push_back(DynamicField{id, "#", makeUIntNode(i)});
    }
    DynamicDocument doc;
    doc.root = makeStructNode(typeIdOf<TransformV2WithBag>(), 4, std::move(fields));
    WriteOptions nonDeterministic;
    nonDeterministic.deterministic = false; // keep descending order on the wire
    auto bytes = doc.writeToBytes(nonDeterministic);
    CYKIVE_CHECK(ctx, bytes.isOk());
    if (bytes.isOk()) {
        auto typed = BinaryReader::readDocument<TransformV2WithBag>(bytes.value());
        CYKIVE_CHECK(ctx, typed.isOk());
        if (typed.isOk()) {
            CYKIVE_CHECK_EQ(ctx, typed.value().unknown.size(), size_t{kUnknown});
            const UnknownField* uf = typed.value().unknown.find(65535);
            CYKIVE_CHECK(ctx, uf != nullptr && uf->wireType == WireType::VarIntUnsigned);
        }
    }
}

} // namespace

// ---------------------------------------------------------------------------------------------
// DynamicDocument: pooled nodes (lifetime, mixing with user nodes), allocation budget, mutated
// documents.
// ---------------------------------------------------------------------------------------------
static std::atomic<uint64_t> g_versioningTestAllocs{0};
// MSVC debug iterators allocate a "container proxy" for every std container, so exact budgets
// are only meaningful when iterator debugging is off (Release / RelWithDebInfo builds).
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL > 0
static constexpr bool kVersioningExactBudgets = false;
#else
static constexpr bool kVersioningExactBudgets = true;
#endif
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
// Every non-aligned form is replaced so that new/delete always pair up (sanitizers check it).
void* operator new(size_t n) {
    g_versioningTestAllocs.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n != 0 ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](size_t n) { return ::operator new(n); }
void* operator new(size_t n, const std::nothrow_t&) noexcept {
    g_versioningTestAllocs.fetch_add(1, std::memory_order_relaxed);
    return std::malloc(n != 0 ? n : 1);
}
void* operator new[](size_t n, const std::nothrow_t& tag) noexcept { return ::operator new(n, tag); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete[](void* p, size_t) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }

namespace {

struct DynEntity {
    uint32_t id = 0;
    std::string name;
    Float3 pos{};
    int32_t health = 0;
    std::vector<uint32_t> inventory;
    std::optional<int32_t> target;
    std::map<std::string, int32_t> stats;
};

struct DynWorld {
    std::string level;
    std::vector<DynEntity> entities;
};

} // namespace

namespace cykive {
template <>
struct TypeSchema<DynEntity> {
    static constexpr std::string_view kTypeName = "test.DynEntity";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("id", &DynEntity::id);
        s.template field<2>("name", &DynEntity::name);
        s.template field<3>("pos", &DynEntity::pos);
        s.template field<4>("health", &DynEntity::health);
        s.template field<5>("inventory", &DynEntity::inventory);
        s.template field<6>("target", &DynEntity::target);
        s.template field<7>("stats", &DynEntity::stats);
    }
};
template <>
struct TypeSchema<DynWorld> {
    static constexpr std::string_view kTypeName = "test.DynWorld";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("level", &DynWorld::level);
        s.template field<2>("entities", &DynWorld::entities);
    }
};
} // namespace cykive

namespace {

DynWorld makeDynWorld(size_t n, bool withExtras) {
    DynWorld w;
    w.level = "Dungeon_Level_With_Long_Name";
    w.entities.resize(n);
    for (size_t i = 0; i < n; ++i) {
        auto& e = w.entities[i];
        e.id = static_cast<uint32_t>(i);
        e.name = "Orc_" + std::to_string(i);
        e.pos = Float3{static_cast<float>(i), 2.0f, -1.0f};
        e.health = static_cast<int32_t>(i % 50) - 10;
        e.inventory = {7, static_cast<uint32_t>(i)};
        if (withExtras && i % 2 == 0) e.target = static_cast<int32_t>(i + 1);
        if (withExtras && i % 3 == 0) e.stats["str"] = static_cast<int32_t>(i);
    }
    return w;
}

void testDynamicDocumentPooledNodes(test::TestContext& ctx) {
    WriteOptions emb;
    emb.embedSchema = true;
    auto bytes = BinaryWriter::writeDocument(makeDynWorld(50, true), emb);
    CYKIVE_CHECK(ctx, bytes.isOk());
    if (!bytes.isOk()) return;

    std::shared_ptr<DynamicNode> survivor;
    std::string summary;
    {
        auto doc = DynamicDocument::readFromBytes(bytes.value());
        CYKIVE_CHECK(ctx, doc.isOk());
        if (!doc.isOk()) return;
        summary = doc.value().dumpSummary();
        // Re-encoding a pooled tree reproduces the file byte for byte.
        auto again = doc.value().writeToBytes(emb);
        CYKIVE_CHECK(ctx, again.isOk() && again.value() == bytes.value());

        const auto& root = std::get<DynamicStructData>(doc.value().root->payload);
        const DynamicField* entities = root.findField("entities");
        CYKIVE_CHECK(ctx, entities != nullptr && entities->value->wireType == WireType::Sequence);
        if (entities == nullptr) return;
        const auto& seq = std::get<DynamicSequenceData>(entities->value->payload);
        CYKIVE_CHECK(ctx, seq.elements.size() == 50);
        survivor = seq.elements[7];

        // Mixing pooled nodes with user-created nodes, then copying the document.
        DynamicDocument copy = doc.value();
        auto& copyRoot = std::get<DynamicStructData>(copy.root->payload);
        for (auto& f : copyRoot.fields) {
            if (f.name == "level") {
                auto userNode = std::make_shared<DynamicNode>();
                userNode->wireType = WireType::Bytes;
                userNode->valueKindHint = ValueKind::String;
                const std::string lvl = "Replaced";
                userNode->payload = std::vector<uint8_t>(lvl.begin(), lvl.end());
                f.value = userNode;
            }
        }
        auto mixed = copy.writeToBytes(emb);
        CYKIVE_CHECK(ctx, mixed.isOk());
        if (mixed.isOk()) {
            auto typed = BinaryReader::readDocument<DynWorld>(mixed.value());
            CYKIVE_CHECK(ctx, typed.isOk() && typed.value().level == "Replaced" && typed.value().entities.size() == 50);
        }
    }
    // The document is gone; a node taken from it keeps its pool alive.
    CYKIVE_CHECK(ctx, survivor != nullptr && survivor->wireType == WireType::Struct);
    if (survivor != nullptr) {
        const auto& sd = std::get<DynamicStructData>(survivor->payload);
        // Sequence elements carry no schema type hint, so fields are named "#<id>".
        const DynamicField* name = sd.findFieldById(2);
        CYKIVE_CHECK(ctx, name != nullptr && name->value->asUtf8String() == "Orc_7" && name->name == "#2");
        CYKIVE_CHECK(ctx, sd.findFieldById(5) != nullptr && sd.fields.size() == 7);
    }
    survivor.reset();

    // Reading twice gives identical trees.
    auto d1 = DynamicDocument::readFromBytes(bytes.value());
    auto d2 = DynamicDocument::readFromBytes(bytes.value());
    CYKIVE_CHECK(ctx, d1.isOk() && d2.isOk() && DynamicDocument::diff(d1.value(), d2.value()).empty());
    CYKIVE_CHECK(ctx, d1.isOk() && d1.value().dumpSummary() == summary);
}

void testDynamicDocumentAllocationBudget(test::TestContext& ctx) {
    WriteOptions emb;
    emb.embedSchema = true;
    constexpr size_t kEntities = 1000;
    auto bytes = BinaryWriter::writeDocument(makeDynWorld(kEntities, false), emb);
    CYKIVE_CHECK(ctx, bytes.isOk());
    if (!bytes.isOk()) return;
    {
        auto warm = DynamicDocument::readFromBytes(bytes.value());
        CYKIVE_CHECK(ctx, warm.isOk());
    }
    const uint64_t before = g_versioningTestAllocs.load();
    auto doc = DynamicDocument::readFromBytes(bytes.value());
    const uint64_t allocs = g_versioningTestAllocs.load() - before;
    CYKIVE_CHECK(ctx, doc.isOk());
    // Per entity: fields vectors of the entity and of pos, name bytes, inventory bytes, the empty
    // map; nodes and control blocks come from the pool.
    CYKIVE_CHECK(ctx, !kVersioningExactBudgets || allocs <= kEntities * 6 + 64);
    std::cout << "[dynamic allocations] " << allocs << " for " << kEntities << " entities\n";
}

void testDynamicDocumentMutatedInputs(test::TestContext& ctx) {
    WriteOptions wo;
    wo.embedSchema = true;
    wo.computeChecksum = false;
    auto bytes = BinaryWriter::writeDocument(makeDynWorld(6, true), wo);
    CYKIVE_CHECK(ctx, bytes.isOk());
    if (!bytes.isOk()) return;
    uint64_t rng = 0x1234567ULL;
    const auto next = [&rng] {
        rng = rng * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<size_t>(rng >> 33U);
    };
    size_t accepted = 0;
    bool consistent = true;
    for (int it = 0; it < 4000; ++it) {
        std::vector<uint8_t> m = bytes.value();
        const size_t edits = 1 + next() % 3;
        for (size_t e = 0; e < edits; ++e) {
            const size_t pos = kFileHeaderSize + next() % (m.size() - kFileHeaderSize);
            m[pos] = static_cast<uint8_t>(next());
        }
        auto a = DynamicDocument::readFromBytes(m);
        auto b = DynamicDocument::readFromBytes(m);
        if (a.isOk() != b.isOk() || (!a.isOk() && a.status().toString() != b.status().toString())) {
            if (consistent) {
                std::cerr << "[dynamic mutated] nondeterministic: " << a.status().toString() << " / "
                          << b.status().toString() << "\n";
            }
            consistent = false;
            continue;
        }
        if (!a.isOk()) continue;
        ++accepted;
        auto re = a.value().writeToBytes(wo);
        if (re.isOk()) {
            auto back = DynamicDocument::readFromBytes(re.value());
            // Deterministic writes sort fields by id, so compare by id (diff), not by dump order.
            const bool same = back.isOk() && DynamicDocument::diff(a.value(), back.value()).empty();
            if (!same && consistent) {
                std::cerr << "[dynamic mutated] re-read mismatch: "
                          << (back.isOk() ? std::string("ok") : back.status().toString()) << "\n"
                          << a.value().dumpSummary() << "\n----\n"
                          << (back.isOk() ? back.value().dumpSummary() : std::string()) << "\n";
            }
            consistent = consistent && same;
        }
    }
    CYKIVE_CHECK(ctx, consistent);
    CYKIVE_CHECK(ctx, accepted > 100);
}

} // namespace

int main() {
    cykive::test::TestContext ctx;
    testDynamicDocumentPooledNodes(ctx);
    testDynamicDocumentAllocationBudget(ctx);
    testDynamicDocumentMutatedInputs(ctx);
    testFrozenBinaryFixtures(ctx);
    testMigrationGraphValidation(ctx);
    testNestedIndependentVersioning(ctx);
    testForwardCompatRoundTrip(ctx);
    testSelfDescribingAndDiff(ctx);
    testDynamicDocumentStrictReading(ctx);
    testDynamicDocumentWriterValidation(ctx);
    testDynamicJsonStringSequenceRoundTrip(ctx);
    testUnknownFieldsBagScaling(ctx);
    return ctx.summary("VersioningRegression");
}
