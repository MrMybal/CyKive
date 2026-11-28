// Optional LZ4 / Zstd codecs (built only with CYKIVE_WITH_LZ4 and/or CYKIVE_WITH_ZSTD).
#include "cykive/CyKive.h"
#include "TestHarness.h"

#if defined(CYKIVE_HAS_LZ4)
#include "cykive/compression/Lz4Codec.h"
#endif
#if defined(CYKIVE_HAS_ZSTD)
#include "cykive/compression/ZstdCodec.h"
#endif

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace {

using namespace cykive;

struct CcVec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

struct CcEntity {
    uint32_t id = 0;
    std::string prefab;
    CcVec3 position;
    int32_t health = 100;
    bool alive = true;
    std::vector<uint32_t> inventory;
};

struct CcSaveGame {
    std::string profile;
    uint64_t playTimeSeconds = 0;
    std::vector<CcEntity> entities;
    std::map<std::string, int32_t> questFlags;
    std::vector<uint8_t> fogOfWar;
};

} // namespace

namespace cykive {
template <>
struct TypeSchema<CcVec3> {
    static constexpr std::string_view kTypeName = "cc.Vec3";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("x", &CcVec3::x);
        s.template field<2>("y", &CcVec3::y);
        s.template field<3>("z", &CcVec3::z);
    }
};
template <>
struct TypeSchema<CcEntity> {
    static constexpr std::string_view kTypeName = "cc.Entity";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("id", &CcEntity::id);
        s.template field<2>("prefab", &CcEntity::prefab);
        s.template field<3>("position", &CcEntity::position);
        s.template field<4>("health", &CcEntity::health);
        s.template field<5>("alive", &CcEntity::alive);
        s.template field<6>("inventory", &CcEntity::inventory);
    }
};
template <>
struct TypeSchema<CcSaveGame> {
    static constexpr std::string_view kTypeName = "cc.SaveGame";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("profile", &CcSaveGame::profile);
        s.template field<2>("playTimeSeconds", &CcSaveGame::playTimeSeconds);
        s.template field<3>("entities", &CcSaveGame::entities);
        s.template field<4>("questFlags", &CcSaveGame::questFlags);
        s.template field<5>("fogOfWar", &CcSaveGame::fogOfWar);
    }
};
} // namespace cykive

namespace {

CcSaveGame makeSave() {
    static const char* const kPrefabs[] = {"Goblin", "GoblinArcher", "Wolf", "Chest", "Villager"};
    CcSaveGame save;
    save.profile = "Player One";
    save.playTimeSeconds = 123456;
    uint32_t rng = 12345U;
    for (uint32_t i = 0; i < 400; ++i) {
        rng = rng * 1664525U + 1013904223U;
        CcEntity e;
        e.id = 1000U + i;
        e.prefab = kPrefabs[i % 5U];
        e.position = CcVec3{static_cast<float>(i % 40U) * 2.0f, 0.0f, static_cast<float>(i / 40U) * 2.0f};
        e.health = 100 - static_cast<int32_t>(rng % 4U) * 25;
        e.alive = e.health > 0;
        e.inventory = {1U, 2U, 3U, i % 7U};
        save.entities.push_back(e);
    }
    for (int q = 0; q < 50; ++q) {
        save.questFlags["quest_" + std::to_string(q)] = q % 3;
    }
    save.fogOfWar.assign(64U * 1024U, 0);
    for (size_t i = 0; i < save.fogOfWar.size(); i += 97U) {
        save.fogOfWar[i] = 0xFF;
    }
    return save;
}

bool sameSave(const CcSaveGame& a, const CcSaveGame& b) {
    if (a.profile != b.profile || a.playTimeSeconds != b.playTimeSeconds || a.questFlags != b.questFlags ||
        a.fogOfWar != b.fogOfWar || a.entities.size() != b.entities.size()) {
        return false;
    }
    for (size_t i = 0; i < a.entities.size(); ++i) {
        const CcEntity& x = a.entities[i];
        const CcEntity& y = b.entities[i];
        if (x.id != y.id || x.prefab != y.prefab || x.position.x != y.position.x || x.position.y != y.position.y ||
            x.position.z != y.position.z || x.health != y.health || x.alive != y.alive || x.inventory != y.inventory) {
            return false;
        }
    }
    return true;
}

// Splits a compressed document payload into (codec input, declared size): header | codecId:4 | varint | data.
bool splitCompressedDocument(
    const std::vector<uint8_t>& doc,
    std::span<const uint8_t>& data,
    uint64_t& declared) {
    if (doc.size() < kFileHeaderSize + 5U) return false;
    size_t pos = kFileHeaderSize + 4U;
    if (!readVarUInt(doc.data(), doc.size(), pos, declared).isOk()) return false;
    data = std::span<const uint8_t>(doc.data() + pos, doc.size() - pos);
    return true;
}

void checkCodec(test::TestContext& ctx, const ICompressionCodec& codec, const char* name) {
    std::cout << "[CompressionCodecs] codec " << name << "\n";
    const CcSaveGame save = makeSave();

    // 1) Document round trip, smaller than the raw document.
    WriteOptions wo;
    wo.compression = &codec;
    auto compressed = BinaryWriter::writeDocument(save, wo);
    auto raw = BinaryWriter::writeDocument(save);
    CYKIVE_CHECK(ctx, compressed.isOk());
    CYKIVE_CHECK(ctx, raw.isOk());
    if (!compressed || !raw) return;
    std::cout << "  raw=" << raw.value().size() << " compressed=" << compressed.value().size() << "\n";
    CYKIVE_CHECK(ctx, compressed.value().size() < raw.value().size() / 4U);

    ReadOptions ro;
    ro.compression = &codec;
    auto restored = BinaryReader::readDocument<CcSaveGame>(compressed.value(), ro);
    CYKIVE_CHECK(ctx, restored.isOk());
    if (restored) {
        CYKIVE_CHECK(ctx, sameSave(restored.value(), save));
    }

    // Without the codec, or with another codec ID, reading fails cleanly.
    auto noCodec = BinaryReader::readDocument<CcSaveGame>(compressed.value());
    CYKIVE_CHECK_EQ(ctx, noCodec.status().code, ErrorCode::CompressionError);
    RleCompressionCodec rle;
    ReadOptions wrongCodec;
    wrongCodec.compression = &rle;
    auto mismatch = BinaryReader::readDocument<CcSaveGame>(compressed.value(), wrongCodec);
    CYKIVE_CHECK_EQ(ctx, mismatch.status().code, ErrorCode::CompressionError);

    // Corrupted compressed payload: the document checksum rejects it.
    {
        std::vector<uint8_t> bad = compressed.value();
        bad[bad.size() / 2U] ^= 0x5AU;
        auto r = BinaryReader::readDocument<CcSaveGame>(bad, ro);
        CYKIVE_CHECK(ctx, !r.isOk());
    }

    // Allocation limit applies to the declared uncompressed size of the document.
    {
        ReadOptions tight = ro;
        tight.limits.maxTotalAllocationBytes = 1024;
        auto r = BinaryReader::readDocument<CcSaveGame>(compressed.value(), tight);
        CYKIVE_CHECK_EQ(ctx, r.status().code, ErrorCode::AllocationLimitExceeded);
    }

    // 2) Codec level: exact round trip of the document body, then hostile inputs.
    std::span<const uint8_t> data;
    uint64_t declared = 0;
    CYKIVE_CHECK(ctx, splitCompressedDocument(compressed.value(), data, declared));
    const ReadLimits limits{};
    std::vector<uint8_t> out;
    CYKIVE_CHECK(ctx, codec.decompress(data, declared, out, limits).isOk());
    CYKIVE_CHECK_EQ(ctx, static_cast<uint64_t>(out.size()), declared);

    // Truncated payload.
    for (size_t cut : {size_t(1), size_t(7), data.size() / 2U}) {
        std::vector<uint8_t> o;
        Status st = codec.decompress(data.first(data.size() - cut), declared, o, limits);
        CYKIVE_CHECK_EQ(ctx, st.code, ErrorCode::CompressionError);
        CYKIVE_CHECK(ctx, o.empty());
    }

    // Garbage payload.
    {
        std::vector<uint8_t> garbage(data.size(), 0xFFU);
        std::vector<uint8_t> o;
        CYKIVE_CHECK_EQ(ctx, codec.decompress(garbage, declared, o, limits).code, ErrorCode::CompressionError);
        CYKIVE_CHECK(ctx, o.empty());
    }

    // Wrong declared size (one byte off either way, and a lot smaller).
    for (uint64_t wrong : {declared + 1U, declared - 1U, declared / 2U}) {
        std::vector<uint8_t> o;
        CYKIVE_CHECK_EQ(ctx, codec.decompress(data, wrong, o, limits).code, ErrorCode::CompressionError);
        CYKIVE_CHECK(ctx, o.empty());
    }

    // Declared size above ReadLimits / SIZE_MAX: rejected before any allocation.
    {
        ReadLimits small;
        small.maxTotalAllocationBytes = declared - 1U;
        std::vector<uint8_t> o;
        CYKIVE_CHECK_EQ(ctx, codec.decompress(data, declared, o, small).code, ErrorCode::AllocationLimitExceeded);
        CYKIVE_CHECK_EQ(ctx, o.capacity(), size_t(0));

        ReadLimits huge;
        huge.maxTotalAllocationBytes = ~0ULL;
        CYKIVE_CHECK(ctx, !codec.decompress(data, ~0ULL, o, huge).isOk());
        CYKIVE_CHECK_EQ(ctx, o.capacity(), size_t(0));
        CYKIVE_CHECK(ctx, !codec.decompress(data, 1ULL << 40U, o, huge).isOk());
        CYKIVE_CHECK_EQ(ctx, o.capacity(), size_t(0));
    }

    // Decompression bomb: a few bytes claiming 200 MiB (within the default 256 MiB budget).
    {
        const std::vector<uint8_t> tiny{0x1FU, 0x00U, 0x01U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U, 0x00U};
        std::vector<uint8_t> o;
        Status st = codec.decompress(tiny, 200ULL * 1024ULL * 1024ULL, o, limits);
        CYKIVE_CHECK_EQ(ctx, st.code, ErrorCode::CompressionError);
        CYKIVE_CHECK_EQ(ctx, o.capacity(), size_t(0));
    }

    // 3) Raw codec round trips: empty, tiny, incompressible-ish and highly compressible inputs.
    std::vector<std::vector<uint8_t>> inputs;
    inputs.emplace_back();
    inputs.push_back({42U});
    {
        std::vector<uint8_t> noise(10000);
        uint32_t s = 7U;
        for (auto& b : noise) {
            s = s * 1103515245U + 12345U;
            b = static_cast<uint8_t>(s >> 24U);
        }
        inputs.push_back(noise);
    }
    inputs.emplace_back(4U * 1024U * 1024U, uint8_t{0}); // near the codec's best ratio
    for (const auto& in : inputs) {
        std::vector<uint8_t> c;
        std::vector<uint8_t> d;
        CYKIVE_CHECK(ctx, codec.compress(in, c).isOk());
        CYKIVE_CHECK(ctx, codec.decompress(c, in.size(), d, limits).isOk());
        CYKIVE_CHECK(ctx, d == in);
    }
}

} // namespace

int main() {
    test::TestContext ctx;
    int codecs = 0;
#if defined(CYKIVE_HAS_LZ4)
    {
        ++codecs;
        CYKIVE_CHECK_EQ(ctx, Lz4CompressionCodec::kCodecId, 0x4C5A3431U);
        Lz4CompressionCodec lz4;
        checkCodec(ctx, lz4, "lz4 (default)");
        Lz4CompressionCodec lz4hc(9);
        checkCodec(ctx, lz4hc, "lz4 HC level 9");
        Lz4CompressionCodec lz4fast(-8);
        checkCodec(ctx, lz4fast, "lz4 fast acceleration 8");

        // Every level decodes with any instance (same block format, same codec ID).
        const CcSaveGame save = makeSave();
        WriteOptions wo;
        wo.compression = &lz4hc;
        auto bytes = BinaryWriter::writeDocument(save, wo);
        ReadOptions ro;
        ro.compression = &lz4;
        CYKIVE_CHECK(ctx, bytes.isOk() && BinaryReader::readDocument<CcSaveGame>(bytes.value(), ro).isOk());
    }
#endif
#if defined(CYKIVE_HAS_ZSTD)
    {
        ++codecs;
        CYKIVE_CHECK_EQ(ctx, ZstdCompressionCodec::kCodecId, 0x5A535431U);
        ZstdCompressionCodec zstd;
        CYKIVE_CHECK_EQ(ctx, zstd.level(), 3);
        checkCodec(ctx, zstd, "zstd (default)");
        ZstdCompressionCodec zstd1(1);
        checkCodec(ctx, zstd1, "zstd level 1");
        ZstdCompressionCodec zstd19(19);
        checkCodec(ctx, zstd19, "zstd level 19");
        ZstdCompressionCodec clamped(1000);
        CYKIVE_CHECK_EQ(ctx, clamped.level(), ZSTD_maxCLevel());

        // Trailing bytes after the frame are rejected.
        const std::vector<uint8_t> in(1000, uint8_t{7});
        std::vector<uint8_t> c;
        CYKIVE_CHECK(ctx, zstd.compress(in, c).isOk());
        c.push_back(0);
        std::vector<uint8_t> d;
        CYKIVE_CHECK_EQ(ctx, zstd.decompress(c, in.size(), d, ReadLimits{}).code, ErrorCode::CompressionError);
    }
#endif
#if defined(CYKIVE_HAS_LZ4) && defined(CYKIVE_HAS_ZSTD)
    {
        // A document written with one codec is not readable with the other.
        Lz4CompressionCodec lz4;
        ZstdCompressionCodec zstd;
        WriteOptions wo;
        wo.compression = &lz4;
        auto bytes = BinaryWriter::writeDocument(makeSave(), wo);
        ReadOptions ro;
        ro.compression = &zstd;
        CYKIVE_CHECK(ctx, bytes.isOk());
        CYKIVE_CHECK_EQ(ctx, BinaryReader::readDocument<CcSaveGame>(bytes.value(), ro).status().code,
                        ErrorCode::CompressionError);
    }
#endif
    CYKIVE_CHECK(ctx, codecs > 0);
    return ctx.summary("CompressionCodecs");
}
