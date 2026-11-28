#include "cykive/CyKive.h"
#include "GoldenWireFormat.h"
#include "TestHarness.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace {

using namespace cykive;

enum class LightKind : uint16_t {
    Point = 1,
    Spot = 2,
    Directional = 3
};

struct ColorRgba {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
    bool operator==(const ColorRgba&) const = default;
};

struct PolyComponent {
    virtual ~PolyComponent() = default;
    [[nodiscard]] virtual TypeId cykiveTypeId() const noexcept = 0;
};

struct MeshComponent : PolyComponent {
    std::string meshAsset = "cube.mesh";
    uint32_t lodMask = 0xFF;
    [[nodiscard]] TypeId cykiveTypeId() const noexcept override {
        return typeIdFromName("bin.MeshComponent");
    }
};

struct AudioComponent : PolyComponent {
    float gainDb = -3.0f;
    bool spatial = true;
    [[nodiscard]] TypeId cykiveTypeId() const noexcept override {
        return typeIdFromName("bin.AudioComponent");
    }
};

struct SceneObject {
    uint64_t id = 0;
    std::string name;
    LightKind kind = LightKind::Point;
    ColorRgba tint{};
    std::vector<float> vertices;
    std::array<int32_t, 4> layers{0, 0, 0, 0};
    std::vector<uint8_t> rawBlob;
    std::optional<double> radius;
    std::variant<int32_t, double, std::string> payload = 0;
    std::map<std::string, int64_t> orderedMeta;
    std::unordered_map<std::string, float> unorderedWeights;
    std::unique_ptr<PolyComponent> mainComponent;
    std::shared_ptr<PolyComponent> auxComponent;
    int32_t runtimeCache = 999; // Transient: never serialized.
};

// Auto-evolution test structs sharing the same logical type name.
struct EvolutionOld {
    int32_t count = 0;
    float temperature = 0.0f;
    uint16_t flags = 0;
    std::string obsoleteNote;
    std::vector<float> samples;
};

struct EvolutionNew {
    int64_t count = 0;            // Promoted int32 -> int64
    double temperature = 0.0;     // Promoted float -> double
    uint64_t flags = 0;           // Promoted uint16 -> uint64
    // Field 4 (obsoleteNote) removed -> skipped automatically!
    std::vector<double> samples;  // Promoted BulkPodArray F32 -> F64
    std::string region = "EU";    // Added field -> defaultValue("EU")
    float priority = 1.0f;        // Added field -> defaultValue(2.5f)
};

// Forward-compatibility via UnknownFieldsBag.
struct DocV1WithBag {
    std::string title;
    int32_t versionTag = 1;
    UnknownFieldsBag unknown;
};

struct DocV2Extra {
    std::string title;
    int32_t versionTag = 2;
    double newMetric = 42.75;
    std::vector<int32_t> newIds;
};

} // namespace

namespace cykive {

template <>
struct TypeSchema<ColorRgba> {
    static constexpr std::string_view kTypeName = "bin.ColorRgba";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("r", &ColorRgba::r).defaultValue(1.0f);
        s.template field<2>("g", &ColorRgba::g).defaultValue(1.0f);
        s.template field<3>("b", &ColorRgba::b).defaultValue(1.0f);
        s.template field<4>("a", &ColorRgba::a).defaultValue(1.0f);
    }
};

template <>
struct TypeSchema<PolyComponent> {
    static constexpr std::string_view kTypeName = "bin.PolyComponent";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto&) {}
};

template <>
struct TypeSchema<MeshComponent> {
    static constexpr std::string_view kTypeName = "bin.MeshComponent";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("meshAsset", &MeshComponent::meshAsset).defaultValue(std::string("cube.mesh"));
        s.template field<2>("lodMask", &MeshComponent::lodMask).defaultValue(uint32_t(0xFF));
    }
};

template <>
struct TypeSchema<AudioComponent> {
    static constexpr std::string_view kTypeName = "bin.AudioComponent";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("gainDb", &AudioComponent::gainDb).defaultValue(-3.0f);
        s.template field<2>("spatial", &AudioComponent::spatial).defaultValue(true);
    }
};

template <>
struct TypeSchema<SceneObject> {
    static constexpr std::string_view kTypeName = "bin.SceneObject";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("id", &SceneObject::id);
        s.template field<2>("name", &SceneObject::name);
        s.template field<3>("kind", &SceneObject::kind);
        s.template field<4>("tint", &SceneObject::tint);
        s.template field<5>("vertices", &SceneObject::vertices);
        s.template field<6>("layers", &SceneObject::layers);
        s.template field<7>("rawBlob", &SceneObject::rawBlob);
        s.template field<8>("radius", &SceneObject::radius);
        s.template field<9>("payload", &SceneObject::payload);
        s.template field<10>("orderedMeta", &SceneObject::orderedMeta);
        s.template field<11>("unorderedWeights", &SceneObject::unorderedWeights);
        s.template field<12>("mainComponent", &SceneObject::mainComponent);
        s.template field<13>("auxComponent", &SceneObject::auxComponent);
        s.template field<14>("runtimeCache", &SceneObject::runtimeCache)
            .defaultValue(123)
            .transient();
    }
};

template <>
struct TypeSchema<EvolutionOld> {
    static constexpr std::string_view kTypeName = "bin.Evolution";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("count", &EvolutionOld::count);
        s.template field<2>("temperature", &EvolutionOld::temperature);
        s.template field<3>("flags", &EvolutionOld::flags);
        s.template field<4>("obsoleteNote", &EvolutionOld::obsoleteNote);
        s.template field<5>("samples", &EvolutionOld::samples);
    }
};

template <>
struct TypeSchema<EvolutionNew> {
    static constexpr std::string_view kTypeName = "bin.Evolution";
    static constexpr SchemaVersion kVersion = 2;
    static void describe(auto& s) {
        s.template field<1>("count", &EvolutionNew::count);
        s.template field<2>("temperature", &EvolutionNew::temperature);
        s.template field<3>("flags", &EvolutionNew::flags);
        s.template field<5>("samples", &EvolutionNew::samples);
        s.template field<6>("region", &EvolutionNew::region).defaultValue(std::string("EU"));
        s.template field<7>("priority", &EvolutionNew::priority).defaultValue(2.5f);
    }
};

template <>
struct TypeSchema<DocV1WithBag> {
    static constexpr std::string_view kTypeName = "bin.ForwardDoc";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("title", &DocV1WithBag::title);
        s.template field<2>("versionTag", &DocV1WithBag::versionTag);
        s.unknownFields(&DocV1WithBag::unknown);
    }
};

template <>
struct TypeSchema<DocV2Extra> {
    static constexpr std::string_view kTypeName = "bin.ForwardDoc";
    static constexpr SchemaVersion kVersion = 2;
    static void describe(auto& s) {
        s.template field<1>("title", &DocV2Extra::title);
        s.template field<2>("versionTag", &DocV2Extra::versionTag);
        s.template field<3>("newMetric", &DocV2Extra::newMetric);
        s.template field<4>("newIds", &DocV2Extra::newIds);
    }
};

} // namespace cykive

namespace {

void testFullRoundTripAndPolymorphism(test::TestContext& ctx) {
    TypeRegistry reg;
    registerPolymorphicBinary<PolyComponent, MeshComponent>(reg);
    registerPolymorphicBinary<PolyComponent, AudioComponent>(reg);

    SceneObject src;
    src.id = 0x123456789ABCDEF0ULL;
    src.name = "HeroLight";
    src.kind = LightKind::Spot;
    src.tint = ColorRgba{0.25f, 0.5f, 0.75f, 1.0f};
    src.vertices = {1.0f, -2.5f, 3.25f, 4.0f, 5.5f, -6.75f};
    src.layers = {-10, 0, 42, 999};
    src.rawBlob = {0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0xFF};
    src.radius = 12.345;
    src.payload = std::string("variant_text");
    src.orderedMeta = {{"alpha", -100}, {"beta", 200}};
    src.unorderedWeights = {{"z", 1.5f}, {"a", 2.5f}, {"m", 3.5f}};
    auto mesh = std::make_unique<MeshComponent>();
    mesh->meshAsset = "hero.mesh";
    mesh->lodMask = 0x0F;
    src.mainComponent = std::move(mesh);
    auto audio = std::make_shared<AudioComponent>();
    audio->gainDb = -6.5f;
    audio->spatial = false;
    src.auxComponent = audio;
    src.runtimeCache = 7777;

    WriteOptions wOpts;
    wOpts.typeRegistry = &reg;
    auto bytesRes = BinaryWriter::writeDocument(src, wOpts);
    CYKIVE_CHECK(ctx, bytesRes.isOk());
    if (!bytesRes) return;

    ReadOptions rOpts;
    rOpts.typeRegistry = &reg;
    SceneObject dst;
    dst.runtimeCache = 5555;
    Status st = BinaryReader::readDocument(bytesRes.value(), dst, rOpts);
    CYKIVE_CHECK(ctx, st.isOk());

    CYKIVE_CHECK_EQ(ctx, dst.id, src.id);
    CYKIVE_CHECK_EQ(ctx, dst.name, src.name);
    CYKIVE_CHECK_EQ(ctx, dst.kind, src.kind);
    CYKIVE_CHECK(ctx, dst.tint == src.tint);
    CYKIVE_CHECK(ctx, dst.vertices == src.vertices);
    CYKIVE_CHECK(ctx, dst.layers == src.layers);
    CYKIVE_CHECK(ctx, dst.rawBlob == src.rawBlob);
    CYKIVE_CHECK(ctx, dst.radius.has_value());
    CYKIVE_CHECK(ctx, std::abs(*dst.radius - *src.radius) < 1e-12);
    CYKIVE_CHECK(ctx, dst.payload == src.payload);
    CYKIVE_CHECK(ctx, dst.orderedMeta == src.orderedMeta);
    CYKIVE_CHECK(ctx, dst.unorderedWeights == src.unorderedWeights);
    CYKIVE_CHECK_EQ(ctx, dst.runtimeCache, 123); // Transient field reset to schema default.

    auto* dstMesh = dynamic_cast<MeshComponent*>(dst.mainComponent.get());
    CYKIVE_CHECK(ctx, dstMesh != nullptr);
    if (dstMesh != nullptr) {
        CYKIVE_CHECK_EQ(ctx, dstMesh->meshAsset, std::string("hero.mesh"));
        CYKIVE_CHECK_EQ(ctx, dstMesh->lodMask, uint32_t(0x0F));
    }
    auto* dstAudio = dynamic_cast<AudioComponent*>(dst.auxComponent.get());
    CYKIVE_CHECK(ctx, dstAudio != nullptr);
    if (dstAudio != nullptr) {
        CYKIVE_CHECK(ctx, std::abs(dstAudio->gainDb - (-6.5f)) < 1e-6f);
        CYKIVE_CHECK_EQ(ctx, dstAudio->spatial, false);
    }

    // Corrupt a single payload bit -> checksum mismatch must trigger.
    auto corrupted = bytesRes.value();
    corrupted.back() ^= 0x01U;
    SceneObject badDst;
    Status badSt = BinaryReader::readDocument(corrupted, badDst, rOpts);
    CYKIVE_CHECK_EQ(ctx, badSt.code, ErrorCode::ChecksumMismatch);
}

void testBitExactDeterminism(test::TestContext& ctx) {
    SceneObject a;
    a.id = 7;
    a.name = "Det";
    a.tint.r = std::bit_cast<float>(0x7FC01234U); // NaN payload A
    a.vertices = {1.0f, std::bit_cast<float>(0xFFC09999U), 3.0f};
    a.unorderedWeights.reserve(32);
    a.unorderedWeights["k3"] = 3.0f;
    a.unorderedWeights["k1"] = 1.0f;
    a.unorderedWeights["k2"] = 2.0f;
    a.unorderedWeights["k0"] = 0.0f;

    SceneObject b;
    b.id = 7;
    b.name = "Det";
    b.tint.r = std::bit_cast<float>(0xFFC0ABCDU); // Different NaN payload B
    b.vertices = {1.0f, std::bit_cast<float>(0x7FC00001U), 3.0f};
    b.unorderedWeights.reserve(4);
    b.unorderedWeights["k0"] = 0.0f;
    b.unorderedWeights["k2"] = 2.0f;
    b.unorderedWeights["k1"] = 1.0f;
    b.unorderedWeights["k3"] = 3.0f;

    auto bytesA = BinaryWriter::writeDocument(a);
    auto bytesB = BinaryWriter::writeDocument(b);
    CYKIVE_CHECK(ctx, bytesA.isOk());
    CYKIVE_CHECK(ctx, bytesB.isOk());
    CYKIVE_CHECK(ctx, bytesA.value() == bytesB.value());
    CYKIVE_CHECK_EQ(
        ctx,
        xxh64(bytesA.value().data(), bytesA.value().size(), 0ULL),
        xxh64(bytesB.value().data(), bytesB.value().size(), 0ULL));
}

void testAutoEvolutionAndForwardCompat(test::TestContext& ctx) {
    EvolutionOld oldObj;
    oldObj.count = -42000;
    oldObj.temperature = 36.5f;
    oldObj.flags = 0xCAFE;
    oldObj.obsoleteNote = "deprecated string that must be skipped";
    oldObj.samples = {1.25f, -2.5f, 3.75f, 4.0f};

    auto oldBytes = BinaryWriter::writeDocument(oldObj);
    CYKIVE_CHECK(ctx, oldBytes.isOk());

    auto newRes = BinaryReader::readDocument<EvolutionNew>(oldBytes.value());
    CYKIVE_CHECK(ctx, newRes.isOk());
    if (newRes) {
        const auto& n = newRes.value();
        CYKIVE_CHECK_EQ(ctx, n.count, int64_t(-42000));
        CYKIVE_CHECK(ctx, std::abs(n.temperature - 36.5) < 1e-6);
        CYKIVE_CHECK_EQ(ctx, n.flags, uint64_t(0xCAFE));
        CYKIVE_CHECK_EQ(ctx, n.samples.size(), size_t(4));
        CYKIVE_CHECK(ctx, std::abs(n.samples[0] - 1.25) < 1e-6);
        CYKIVE_CHECK(ctx, std::abs(n.samples[1] - (-2.5)) < 1e-6);
        CYKIVE_CHECK_EQ(ctx, n.region, std::string("EU"));
        CYKIVE_CHECK(ctx, std::abs(n.priority - 2.5f) < 1e-6f);
    }

    // Forward compatibility round-trip via UnknownFieldsBag:
    // v2 -> read by v1 app -> re-saved by v1 app -> read back by v2 app with zero data loss!
    DocV2Extra v2Src;
    v2Src.title = "EternalSave";
    v2Src.versionTag = 2;
    v2Src.newMetric = 987.654321;
    v2Src.newIds = {10, 20, 30, 40};

    auto v2Bytes = BinaryWriter::writeDocument(v2Src);
    CYKIVE_CHECK(ctx, v2Bytes.isOk());

    auto v1Loaded = BinaryReader::readDocument<DocV1WithBag>(v2Bytes.value());
    CYKIVE_CHECK(ctx, v1Loaded.isOk());
    if (v1Loaded) {
        CYKIVE_CHECK_EQ(ctx, v1Loaded.value().title, std::string("EternalSave"));
        CYKIVE_CHECK_EQ(ctx, v1Loaded.value().unknown.size(), size_t(2));

        // Modify v1 field and re-save.
        v1Loaded.value().title = "EditedByOldApp";
        auto v1Resaved = BinaryWriter::writeDocument(v1Loaded.value());
        CYKIVE_CHECK(ctx, v1Resaved.isOk());

        auto v2Recovered = BinaryReader::readDocument<DocV2Extra>(v1Resaved.value());
        CYKIVE_CHECK(ctx, v2Recovered.isOk());
        if (v2Recovered) {
            CYKIVE_CHECK_EQ(ctx, v2Recovered.value().title, std::string("EditedByOldApp"));
            CYKIVE_CHECK(ctx, std::abs(v2Recovered.value().newMetric - 987.654321) < 1e-12);
            CYKIVE_CHECK(ctx, v2Recovered.value().newIds == v2Src.newIds);
        }
    }
}

void testZeroAllocArenaAndCompression(test::TestContext& ctx) {
    // Zero-alloc Arena decode of BulkPodArray.
    std::vector<float> srcFloats(256);
    for (size_t i = 0; i < srcFloats.size(); ++i) {
        srcFloats[i] = static_cast<float>(i) * 0.5f;
    }

    BinaryWriter bw;
    CYKIVE_CHECK(ctx, bw.writeValue(srcFloats).isOk());

    alignas(64) std::array<uint8_t, 4096> stackBuf{};
    Arena fixedArena(stackBuf.data(), stackBuf.size());
    BinaryReader br(bw.buffer());
    std::span<float> decodedSpan;
    CYKIVE_CHECK(ctx, br.readBulkPodIntoArena<float>(fixedArena, decodedSpan).isOk());
    CYKIVE_CHECK_EQ(ctx, fixedArena.heapAllocations(), size_t(0));
    CYKIVE_CHECK_EQ(ctx, decodedSpan.size(), srcFloats.size());
    for (size_t i = 0; i < srcFloats.size(); ++i) {
        CYKIVE_CHECK_EQ(ctx, decodedSpan[i], srcFloats[i]);
    }

    // Pluggable compression codec round-trip.
    SceneObject sparse;
    sparse.id = 99;
    sparse.name = "SparseMesh";
    sparse.rawBlob.assign(2048, 0x00);
    sparse.vertices.assign(512, 1.0f);

    RleCompressionCodec rle;
    WriteOptions wOpts;
    wOpts.compression = &rle;
    auto compressedBytes = BinaryWriter::writeDocument(sparse, wOpts);
    auto rawBytes = BinaryWriter::writeDocument(sparse);
    CYKIVE_CHECK(ctx, compressedBytes.isOk());
    CYKIVE_CHECK(ctx, rawBytes.isOk());
    CYKIVE_CHECK(ctx, compressedBytes.value().size() < rawBytes.value().size());

    // Reading compressed doc without codec must return CompressionError.
    auto failNoCodec = BinaryReader::readDocument<SceneObject>(compressedBytes.value());
    CYKIVE_CHECK_EQ(ctx, failNoCodec.status().code, ErrorCode::CompressionError);

    // Reading with matching codec succeeds.
    ReadOptions rOpts;
    rOpts.compression = &rle;
    auto okDecomp = BinaryReader::readDocument<SceneObject>(compressedBytes.value(), rOpts);
    CYKIVE_CHECK(ctx, okDecomp.isOk());
    if (okDecomp) {
        CYKIVE_CHECK_EQ(ctx, okDecomp.value().id, uint64_t(99));
        CYKIVE_CHECK(ctx, okDecomp.value().rawBlob == sparse.rawBlob);
        CYKIVE_CHECK(ctx, okDecomp.value().vertices == sparse.vertices);
    }
}

// ---- Single-pass writer: byte-identical to the v0.2 encoder -------------------------------
bool sameBytes(const std::vector<uint8_t>& a, const uint8_t* b, size_t n) {
    return a.size() == n && std::equal(a.begin(), a.end(), b);
}

void testGoldenWireFormat(test::TestContext& ctx) {
    using namespace golden;
    const GoldBig big = makeGoldBig();

    auto det = BinaryWriter::writeDocument(big);
    CYKIVE_CHECK(ctx, det.isOk());
    CYKIVE_CHECK(ctx, sameBytes(det.value(), kGoldBigDeterministic, sizeof(kGoldBigDeterministic)));

    GoldShuffled sh{-3, 4, "mid"};
    CYKIVE_CHECK(ctx, sameBytes(BinaryWriter::writeDocument(sh).value(), kGoldShuffledDeterministic,
                                sizeof(kGoldShuffledDeterministic)));
    WriteOptions insertion;
    insertion.deterministic = false;
    insertion.computeChecksum = false;
    CYKIVE_CHECK(ctx, sameBytes(BinaryWriter::writeDocument(sh, insertion).value(), kGoldShuffledInsertionOrder,
                                sizeof(kGoldShuffledInsertionOrder)));

    WriteOptions emb;
    emb.embedSchema = true;
    CYKIVE_CHECK(ctx, sameBytes(BinaryWriter::writeDocument(GoldLeaf{1, "s"}, emb).value(), kGoldLeafEmbeddedSchema,
                                sizeof(kGoldLeafEmbeddedSchema)));

    RleCompressionCodec rle;
    WriteOptions comp;
    comp.compression = &rle;
    CYKIVE_CHECK(ctx, sameBytes(BinaryWriter::writeDocument(big, comp).value(), kGoldBigRle, sizeof(kGoldBigRle)));

    // Decoding the golden bytes and re-encoding is stable.
    auto decoded = BinaryReader::readDocument<GoldBig>(
        std::span<const uint8_t>(kGoldBigDeterministic, sizeof(kGoldBigDeterministic)));
    CYKIVE_CHECK(ctx, decoded.isOk());
    if (decoded) {
        CYKIVE_CHECK_EQ(ctx, decoded.value().inner.s, big.inner.s);
        CYKIVE_CHECK(ctx, decoded.value().owned != nullptr && decoded.value().owned->s == "owned");
        CYKIVE_CHECK(ctx, decoded.value().nested.has_value() && !decoded.value().nested->has_value());
        CYKIVE_CHECK(ctx, sameBytes(BinaryWriter::writeDocument(decoded.value()).value(), kGoldBigDeterministic,
                                    sizeof(kGoldBigDeterministic)));
    }

    // Reusing one writer and one output buffer gives the same bytes every time.
    BinaryWriter reusable;
    std::vector<uint8_t> out;
    for (int i = 0; i < 3; ++i) {
        CYKIVE_CHECK(ctx, reusable.writeDocumentTo(out, big).isOk());
        CYKIVE_CHECK(ctx, sameBytes(out, kGoldBigDeterministic, sizeof(kGoldBigDeterministic)));
    }
    std::vector<uint8_t> out2;
    CYKIVE_CHECK(ctx, BinaryWriter::writeDocumentInto(out2, sh).isOk());
    CYKIVE_CHECK(ctx, sameBytes(out2, kGoldShuffledDeterministic, sizeof(kGoldShuffledDeterministic)));
}

// ---- Strict reader / writer hardening -----------------------------------------------------
struct StrSeqDoc {
    std::vector<std::string> v;
};
struct PtrEnumDoc {
    std::unique_ptr<LightKind> kind; // LightKind has no EnumSchema -> no stable TypeId
};
struct TreeNode {
    int32_t value = 0;
    std::vector<TreeNode> kids;
};
struct LeafHolder {
    std::vector<golden::GoldLeaf> leaves;
};
} // namespace

namespace cykive {
template <>
struct TypeSchema<StrSeqDoc> {
    static constexpr std::string_view kTypeName = "test.StrSeqDoc";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("v", &StrSeqDoc::v); }
};
template <>
struct TypeSchema<PtrEnumDoc> {
    static constexpr std::string_view kTypeName = "test.PtrEnumDoc";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("kind", &PtrEnumDoc::kind); }
};
template <>
struct TypeSchema<TreeNode> {
    static constexpr std::string_view kTypeName = "test.TreeNode";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("value", &TreeNode::value);
        s.template field<2>("kids", &TreeNode::kids);
    }
};
template <>
struct TypeSchema<LeafHolder> {
    static constexpr std::string_view kTypeName = "test.LeafHolder";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("leaves", &LeafHolder::leaves); }
};
} // namespace cykive

namespace {

void appendVarU(std::vector<uint8_t>& b, uint64_t v) {
    writeVarUInt(b, v);
}

// Frames a raw root struct body (version, fieldCount, fields...) as a checksummed document.
template <typename T>
std::vector<uint8_t> frameDocument(const std::vector<uint8_t>& structBody) {
    std::vector<uint8_t> payload;
    appendVarU(payload, structBody.size());
    payload.insert(payload.end(), structBody.begin(), structBody.end());
    FileHeader h;
    h.flags = HeaderFlags::Deterministic | HeaderFlags::HasChecksum;
    h.rootSchemaVersion = 1;
    h.rootTypeId = typeIdOf<T>();
    h.payloadSize = payload.size();
    h.checksumXxh64 = xxh64(payload.data(), payload.size(), 0ULL);
    std::vector<uint8_t> file(kFileHeaderSize);
    encodeFileHeader(h, file.data());
    file.insert(file.end(), payload.begin(), payload.end());
    return file;
}

void testStrictReaderHardening(test::TestContext& ctx) {
    // A ~10-byte Sequence of 10M Null elements is rejected before any allocation.
    {
        std::vector<uint8_t> seq;
        appendVarU(seq, 10'000'000);
        seq.push_back(static_cast<uint8_t>(WireType::Null));
        std::vector<uint8_t> body = {1, 1, 1, 0, static_cast<uint8_t>(WireType::Sequence)};
        appendVarU(body, seq.size());
        body.insert(body.end(), seq.begin(), seq.end());
        StrSeqDoc out;
        Status st = BinaryReader::readDocument(frameDocument<StrSeqDoc>(body), out);
        CYKIVE_CHECK_EQ(ctx, st.code, ErrorCode::TypeMismatch);
    }
    // Trailing garbage inside a Sequence block is rejected.
    {
        std::vector<uint8_t> seq = {1, static_cast<uint8_t>(WireType::Bytes), 1, 'a', 0xEE};
        std::vector<uint8_t> body = {1, 1, 1, 0, static_cast<uint8_t>(WireType::Sequence)};
        appendVarU(body, seq.size());
        body.insert(body.end(), seq.begin(), seq.end());
        StrSeqDoc out;
        CYKIVE_CHECK_EQ(ctx, BinaryReader::readDocument(frameDocument<StrSeqDoc>(body), out).code,
                        ErrorCode::InvalidFormat);
    }
    // Duplicate FieldIds are rejected.
    {
        std::vector<uint8_t> body = {1, 2,
                                     1, 0, static_cast<uint8_t>(WireType::VarIntSigned), 2,
                                     1, 0, static_cast<uint8_t>(WireType::VarIntSigned), 4};
        golden::GoldLeaf out;
        CYKIVE_CHECK_EQ(ctx, BinaryReader::readDocument(frameDocument<golden::GoldLeaf>(body), out).code,
                        ErrorCode::InvalidFormat);
    }
    // Struct schema versions above 32 bits are rejected instead of being truncated.
    {
        std::vector<uint8_t> body;
        appendVarU(body, (1ULL << 32) + 3);
        body.push_back(0);
        golden::GoldLeaf out;
        CYKIVE_CHECK_EQ(ctx, BinaryReader::readDocument(frameDocument<golden::GoldLeaf>(body), out).code,
                        ErrorCode::InvalidFormat);
    }
    // Clearing the HasChecksum header bit no longer disables verification.
    {
        auto bytes = BinaryWriter::writeDocument(golden::GoldLeaf{5, "five"}).value();
        bytes[8] = static_cast<uint8_t>(bytes[8] & ~(1U << 3));
        bytes.back() ^= 0x01;
        golden::GoldLeaf out;
        CYKIVE_CHECK_EQ(ctx, BinaryReader::readDocument(bytes, out).code, ErrorCode::ChecksumMismatch);

        WriteOptions noSum;
        noSum.computeChecksum = false;
        auto unchecked = BinaryWriter::writeDocument(golden::GoldLeaf{5, "five"}, noSum).value();
        CYKIVE_CHECK(ctx, BinaryReader::readDocument(unchecked, out).isOk());
        ReadOptions strict;
        strict.limits.requireChecksum = true;
        CYKIVE_CHECK_EQ(ctx, BinaryReader::readDocument(unchecked, out, strict).code, ErrorCode::ChecksumMismatch);
    }
    // unique_ptr to an enum without EnumSchema survives a round trip (used to come back null).
    {
        PtrEnumDoc doc;
        doc.kind = std::make_unique<LightKind>(LightKind::Spot);
        auto back = BinaryReader::readDocument<PtrEnumDoc>(BinaryWriter::writeDocument(doc).value());
        CYKIVE_CHECK(ctx, back.isOk());
        CYKIVE_CHECK(ctx, back && back.value().kind != nullptr && *back.value().kind == LightKind::Spot);
    }
    // The writer enforces a depth limit (no stack overflow on very deep graphs).
    {
        auto makeChain = [](int depth) {
            TreeNode root;
            TreeNode* cur = &root;
            for (int i = 0; i < depth; ++i) {
                cur->kids.emplace_back();
                cur = &cur->kids.back();
                cur->value = i;
            }
            return root;
        };
        auto deep = BinaryWriter::writeDocument(makeChain(200));
        CYKIVE_CHECK_EQ(ctx, deep.status().code, ErrorCode::DepthLimitExceeded);
        auto shallow = BinaryWriter::writeDocument(makeChain(10));
        CYKIVE_CHECK(ctx, shallow.isOk());
        CYKIVE_CHECK(ctx, BinaryReader::readDocument<TreeNode>(shallow.value()).isOk());
    }
    // Error paths are still reported precisely (built lazily while unwinding).
    {
        LeafHolder h;
        for (int i = 0; i < 5; ++i) h.leaves.push_back(golden::GoldLeaf{i, i == 3 ? std::string(100, 'x') : "ok"});
        ReadOptions tight;
        tight.limits.maxStringBytes = 50;
        LeafHolder out;
        Status st = BinaryReader::readDocument(BinaryWriter::writeDocument(h).value(), out, tight);
        CYKIVE_CHECK_EQ(ctx, st.code, ErrorCode::LimitExceeded);
        CYKIVE_CHECK_EQ(ctx, st.path, std::string("leaves[3].s"));
    }
}

// ---- Zero-copy views ---------------------------------------------------------------------
struct ViewDoc {
    std::string_view name;
    std::span<const uint8_t> pixels;
    int32_t frame = 0;
};
} // namespace

namespace cykive {
template <>
struct TypeSchema<ViewDoc> {
    static constexpr std::string_view kTypeName = "test.ViewDoc";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("name", &ViewDoc::name);
        s.template field<2>("pixels", &ViewDoc::pixels);
        s.template field<3>("frame", &ViewDoc::frame);
    }
};
} // namespace cykive

namespace {

void testZeroCopyViews(test::TestContext& ctx) {
    const std::string name = "atlas_main";
    const std::vector<uint8_t> pixels(300, 0xAB);
    ViewDoc doc{name, pixels, 42};
    auto bytes = BinaryWriter::writeDocument(doc);
    CYKIVE_CHECK(ctx, bytes.isOk());
    const std::vector<uint8_t>& buf = bytes.value();
    ViewDoc out;
    CYKIVE_CHECK(ctx, BinaryReader::readDocument(buf, out).isOk());
    CYKIVE_CHECK(ctx, out.name == name);
    CYKIVE_CHECK_EQ(ctx, out.pixels.size(), pixels.size());
    CYKIVE_CHECK(ctx, std::equal(out.pixels.begin(), out.pixels.end(), pixels.begin()));
    CYKIVE_CHECK_EQ(ctx, out.frame, 42);
    // Views point into the document buffer itself (no copy).
    const auto* lo = buf.data();
    const auto* hi = buf.data() + buf.size();
    CYKIVE_CHECK(ctx, reinterpret_cast<const uint8_t*>(out.name.data()) >= lo &&
                          reinterpret_cast<const uint8_t*>(out.name.data()) < hi);
    CYKIVE_CHECK(ctx, out.pixels.data() >= lo && out.pixels.data() < hi);

    // A compressed document is decoded into a temporary buffer: views are refused.
    RleCompressionCodec rle;
    WriteOptions comp;
    comp.compression = &rle;
    ReadOptions ro;
    ro.compression = &rle;
    ViewDoc fromCompressed;
    CYKIVE_CHECK_EQ(ctx, BinaryReader::readDocument(BinaryWriter::writeDocument(doc, comp).value(), fromCompressed, ro).code,
                    ErrorCode::InvalidArgument);
}

} // namespace

int main() {
    cykive::test::TestContext ctx;
    testFullRoundTripAndPolymorphism(ctx);
    testBitExactDeterminism(ctx);
    testAutoEvolutionAndForwardCompat(ctx);
    testZeroAllocArenaAndCompression(ctx);
    testGoldenWireFormat(ctx);
    testStrictReaderHardening(ctx);
    testZeroCopyViews(ctx);
    return ctx.summary("BinaryRegression");
}
