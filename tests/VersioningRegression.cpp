#include "cykive/CyKive.h"
#include "TestHarness.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <string>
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

int main() {
    cykive::test::TestContext ctx;
    testFrozenBinaryFixtures(ctx);
    testMigrationGraphValidation(ctx);
    testNestedIndependentVersioning(ctx);
    testForwardCompatRoundTrip(ctx);
    testSelfDescribingAndDiff(ctx);
    return ctx.summary("VersioningRegression");
}
