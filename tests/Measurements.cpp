#include "cykive/CyKive.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace {

using namespace cykive;
using Clock = std::chrono::steady_clock;

struct BenchBulkMesh {
    std::vector<float> positions;
};

struct BenchTransformV1 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float yaw = 0.0f;
};

struct BenchTransformV2 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    float qx = 0.0f;
    float qy = 0.0f;
    float qz = 0.0f;
    float qw = 1.0f;
    uint32_t flags = 0;
};

struct BenchEntity {
    uint64_t id = 0;
    std::string name;
    BenchTransformV2 transform{};
    int32_t health = 100;
    int32_t mana = 50;
    float speed = 6.0f;
    std::vector<int32_t> tags;
};

} // namespace

namespace cykive {

template <>
struct TypeSchema<BenchBulkMesh> {
    static constexpr std::string_view kTypeName = "bench.BulkMesh";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("positions", &BenchBulkMesh::positions);
    }
};

template <>
struct TypeSchema<BenchTransformV1> {
    static constexpr std::string_view kTypeName = "bench.Transform";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("x", &BenchTransformV1::x);
        s.template field<2>("y", &BenchTransformV1::y);
        s.template field<3>("z", &BenchTransformV1::z);
        s.template field<4>("yaw", &BenchTransformV1::yaw);
    }
};

template <>
struct TypeSchema<BenchTransformV2> {
    static constexpr std::string_view kTypeName = "bench.Transform";
    static constexpr SchemaVersion kVersion = 2;
    static void describe(auto& s) {
        s.template field<1>("x", &BenchTransformV2::x);
        s.template field<2>("y", &BenchTransformV2::y);
        s.template field<3>("z", &BenchTransformV2::z);
        s.template field<4>("qx", &BenchTransformV2::qx);
        s.template field<5>("qy", &BenchTransformV2::qy);
        s.template field<6>("qz", &BenchTransformV2::qz);
        s.template field<7>("qw", &BenchTransformV2::qw);
        s.template field<8>("flags", &BenchTransformV2::flags);
    }
};

template <>
struct TypeSchema<BenchEntity> {
    static constexpr std::string_view kTypeName = "bench.Entity";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("id", &BenchEntity::id);
        s.template field<2>("name", &BenchEntity::name);
        s.template field<3>("transform", &BenchEntity::transform);
        s.template field<4>("health", &BenchEntity::health);
        s.template field<5>("mana", &BenchEntity::mana);
        s.template field<6>("speed", &BenchEntity::speed);
        s.template field<7>("tags", &BenchEntity::tags);
    }
};

} // namespace cykive

int main() {
    std::cout << "=== CyKive Performance Measurements ===\n";
    std::cout << "Active SIMD backend: " << simdBackendName(activeSimdBackend()) << "\n\n";

    // 1) Bulk POD throughput (16 MiB float array = 4,194,304 floats).
    {
        constexpr size_t kCount = 4 * 1024 * 1024;
        constexpr int kIters = 10;
        BenchBulkMesh mesh;
        mesh.positions.resize(kCount);
        for (size_t i = 0; i < kCount; ++i) {
            mesh.positions[i] = static_cast<float>(i & 1023U) * 0.25f;
        }
        const double bytesPerIter = static_cast<double>(kCount * sizeof(float));

        WriteOptions fastWrite;
        fastWrite.deterministic = true;
        fastWrite.computeChecksum = true;

        std::vector<uint8_t> encoded;
        const auto t0 = Clock::now();
        for (int i = 0; i < kIters; ++i) {
            encoded = BinaryWriter::writeDocument(mesh, fastWrite).value();
        }
        const auto t1 = Clock::now();
        const double writeSec = std::chrono::duration<double>(t1 - t0).count();
        const double writeGbPerSec = (bytesPerIter * kIters) / (writeSec * 1e9);

        BenchBulkMesh decoded;
        const auto t2 = Clock::now();
        for (int i = 0; i < kIters; ++i) {
            (void)BinaryReader::readDocument(encoded, decoded);
        }
        const auto t3 = Clock::now();
        const double readSec = std::chrono::duration<double>(t3 - t2).count();
        const double readGbPerSec = (bytesPerIter * kIters) / (readSec * 1e9);

        std::cout << std::fixed << std::setprecision(2)
                  << "[BulkPodArray 16 MiB + XXH64] write=" << writeGbPerSec
                  << " GB/s, read=" << readGbPerSec << " GB/s\n";
    }

    // 2) Versioned struct throughput (structs/sec).
    {
        constexpr int kIters = 50000;
        BenchEntity ent;
        ent.id = 42;
        ent.name = "HeroUnit_01";
        ent.transform = BenchTransformV2{10.0, 20.0, 30.0, 0.0f, 0.0f, 0.0f, 1.0f, 7};
        ent.tags = {1, 2, 3, 4};

        std::vector<uint8_t> bytes;
        const auto t0 = Clock::now();
        for (int i = 0; i < kIters; ++i) {
            bytes = BinaryWriter::writeDocument(ent).value();
        }
        const auto t1 = Clock::now();
        const double wSec = std::chrono::duration<double>(t1 - t0).count();

        BenchEntity out;
        const auto t2 = Clock::now();
        for (int i = 0; i < kIters; ++i) {
            (void)BinaryReader::readDocument(bytes, out);
        }
        const auto t3 = Clock::now();
        const double rSec = std::chrono::duration<double>(t3 - t2).count();

        std::cout << "[Versioned Structs] write=" << static_cast<uint64_t>(kIters / wSec)
                  << " structs/s, read=" << static_cast<uint64_t>(kIters / rSec)
                  << " structs/s (" << bytes.size() << " bytes)\n";
    }

    // 3) Migration throughput (v1 -> v2).
    {
        constexpr int kIters = 25000;
        MigrationRegistry migrations;
        (void)migrations.addMigration<BenchTransformV1, BenchTransformV2>(
            [](const BenchTransformV1& v1, BenchTransformV2& v2) {
                v2.x = v1.x;
                v2.y = v1.y;
                v2.z = v1.z;
                v2.qz = std::sin(v1.yaw * 0.5f);
                v2.qw = std::cos(v1.yaw * 0.5f);
                v2.flags = 1;
            });
        BenchTransformV1 v1{1.0f, 2.0f, 3.0f, 0.75f};
        const auto v1Bytes = BinaryWriter::writeDocument(v1).value();

        ReadOptions rOpts;
        rOpts.migrations = &migrations;
        BenchTransformV2 out;
        const auto t0 = Clock::now();
        for (int i = 0; i < kIters; ++i) {
            (void)BinaryReader::readDocument(v1Bytes, out, rOpts);
        }
        const auto t1 = Clock::now();
        const double mSec = std::chrono::duration<double>(t1 - t0).count();
        std::cout << "[Migration v1->v2] " << static_cast<uint64_t>(kIters / mSec)
                  << " migrations/s (" << (mSec * 1e6 / kIters) << " us/op)\n";
    }

    // 4) Delta compression ratio & Smallest-Three quaternion compression.
    {
        BenchEntity base;
        base.id = 1001;
        base.name = "CharacterEntity_LongNameForRatio";
        base.transform = BenchTransformV2{100.0, 200.0, 300.0, 0.0f, 0.0f, 0.0f, 1.0f, 0xFF};
        base.health = 100;
        base.mana = 50;
        base.speed = 6.0f;
        base.tags = {10, 20, 30, 40, 50, 60, 70, 80};

        BenchEntity next = base;
        next.health = 95; // Only 1 field changed!

        const auto fullBytes = BinaryWriter::writeDocument(next).value();
        const auto deltaBytes = DeltaCodec::encodeDelta(base, next).value();
        const double ratio = static_cast<double>(fullBytes.size()) / static_cast<double>(deltaBytes.size());

        BitWriter quatBw;
        (void)quatBw.writeUnitQuatSmallestThree(0.183013f, -0.683013f, 0.183013f, 0.683013f, 10);

        std::cout << "[Delta Compression] full=" << fullBytes.size() << " B, delta="
                  << deltaBytes.size() << " B (ratio=" << ratio << "x)\n";
        std::cout << "[Quaternion Smallest-Three (10b)] raw=16 B, packed="
                  << quatBw.byteLength() << " B (ratio="
                  << (16.0 / static_cast<double>(quatBw.byteLength())) << "x)\n";
    }

    return 0;
}
