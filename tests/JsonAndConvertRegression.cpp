#include "cykive/CyKive.h"
#include "TestHarness.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iostream>
#include <new>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

namespace {

using namespace cykive;

enum class ShadingModel : uint8_t {
    Unlit = 0,
    OpenPBR = 1,
    Subsurface = 2
};

struct JsonPolyBase {
    virtual ~JsonPolyBase() = default;
    [[nodiscard]] virtual TypeId cykiveTypeId() const noexcept = 0;
};

struct JsonPolySphere : JsonPolyBase {
    double radius = 1.0;
    [[nodiscard]] TypeId cykiveTypeId() const noexcept override {
        return typeIdFromName("json.PolySphere");
    }
};

struct MaterialPreset {
    std::string displayName = "Untitled";
    ShadingModel shading = ShadingModel::OpenPBR;
    double ior = 1.5;
    std::vector<float> spectralCurve;
    std::vector<uint8_t> thumbnailBytes;
    std::optional<std::string> author;
    std::variant<int32_t, double, std::string> custom = 0;
    std::map<std::string, double> scalars;
    std::unordered_map<std::string, int32_t> flags;
    std::unique_ptr<JsonPolyBase> collider;
};

// JSON Migration chain v1 -> v2 -> v3 -> v4.
struct CameraV1 {
    float fovDeg = 60.0f;
    float nearClip = 0.1f;
};

struct CameraV2 {
    double fovRad = 1.0471975511965976;
    double nearClip = 0.1;
    double farClip = 1000.0;
};

struct CameraV3 {
    double fovRad = 1.0471975511965976;
    double nearClip = 0.1;
    double farClip = 1000.0;
    bool reverseZ = true;
};

struct CameraV4 {
    double fovRad = 1.0471975511965976;
    double nearClip = 0.1;
    double farClip = 1000.0;
    bool reverseZ = true;
    std::string projection = "Perspective";
};

struct AuditVariantNumericDoc {
    std::variant<int32_t, std::vector<int32_t>> var = int32_t(0);
    uint8_t smallU8 = 0;
    int64_t bigI64 = 0;
    float f32 = 0.0f;
    double f64 = 0.0;
};

} // namespace

namespace cykive {

template <>
struct TypeSchema<AuditVariantNumericDoc> {
    static constexpr std::string_view kTypeName = "audit.VariantNumericDoc";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("var", &AuditVariantNumericDoc::var);
        s.template field<2>("smallU8", &AuditVariantNumericDoc::smallU8);
        s.template field<3>("bigI64", &AuditVariantNumericDoc::bigI64);
        s.template field<4>("f32", &AuditVariantNumericDoc::f32);
        s.template field<5>("f64", &AuditVariantNumericDoc::f64);
    }
};

template <>
struct EnumSchema<ShadingModel> {
    static constexpr std::string_view kTypeName = "json.ShadingModel";
    static std::vector<EnumEntry> entries() {
        return {
            {"Unlit", 0},
            {"OpenPBR", 1},
            {"Subsurface", 2}
        };
    }
};

template <>
struct TypeSchema<JsonPolyBase> {
    static constexpr std::string_view kTypeName = "json.PolyBase";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto&) {}
};

template <>
struct TypeSchema<JsonPolySphere> {
    static constexpr std::string_view kTypeName = "json.PolySphere";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("radius", &JsonPolySphere::radius).defaultValue(1.0);
    }
};

template <>
struct TypeSchema<MaterialPreset> {
    static constexpr std::string_view kTypeName = "json.MaterialPreset";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("displayName", &MaterialPreset::displayName)
            .defaultValue(std::string("Untitled"))
            .alias("name")
            .alias("mat_name");
        s.template field<2>("shading", &MaterialPreset::shading)
            .defaultValue(ShadingModel::OpenPBR);
        s.template field<3>("ior", &MaterialPreset::ior)
            .defaultValue(1.5)
            .alias("refractionIndex");
        s.template field<4>("spectralCurve", &MaterialPreset::spectralCurve);
        s.template field<5>("thumbnailBytes", &MaterialPreset::thumbnailBytes);
        s.template field<6>("author", &MaterialPreset::author);
        s.template field<7>("custom", &MaterialPreset::custom);
        s.template field<8>("scalars", &MaterialPreset::scalars);
        s.template field<9>("flags", &MaterialPreset::flags);
        s.template field<10>("collider", &MaterialPreset::collider);
    }
};

template <>
struct TypeSchema<CameraV1> {
    static constexpr std::string_view kTypeName = "cyngine.Camera";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("fovDeg", &CameraV1::fovDeg);
        s.template field<2>("nearClip", &CameraV1::nearClip);
    }
};

template <>
struct TypeSchema<CameraV2> {
    static constexpr std::string_view kTypeName = "cyngine.Camera";
    static constexpr SchemaVersion kVersion = 2;
    static void describe(auto& s) {
        s.template field<1>("fovRad", &CameraV2::fovRad);
        s.template field<2>("nearClip", &CameraV2::nearClip);
        s.template field<3>("farClip", &CameraV2::farClip);
    }
};

template <>
struct TypeSchema<CameraV3> {
    static constexpr std::string_view kTypeName = "cyngine.Camera";
    static constexpr SchemaVersion kVersion = 3;
    static void describe(auto& s) {
        s.template field<1>("fovRad", &CameraV3::fovRad);
        s.template field<2>("nearClip", &CameraV3::nearClip);
        s.template field<3>("farClip", &CameraV3::farClip);
        s.template field<4>("reverseZ", &CameraV3::reverseZ);
    }
};

template <>
struct TypeSchema<CameraV4> {
    static constexpr std::string_view kTypeName = "cyngine.Camera";
    static constexpr SchemaVersion kVersion = 4;
    static void describe(auto& s) {
        s.template field<1>("fovRad", &CameraV4::fovRad);
        s.template field<2>("nearClip", &CameraV4::nearClip);
        s.template field<3>("farClip", &CameraV4::farClip);
        s.template field<4>("reverseZ", &CameraV4::reverseZ);
        s.template field<5>("projection", &CameraV4::projection);
    }
};

} // namespace cykive

namespace {

void testTypedJsonRoundTripAndDeterminism(test::TestContext& ctx) {
    TypeRegistry reg;
    registerPolymorphicBinary<JsonPolyBase, JsonPolySphere>(reg);
    registerPolymorphicJson<JsonPolyBase, JsonPolySphere>(reg);

    MaterialPreset a;
    a.displayName = "Obsidian \"Dark\"\nSlab";
    a.shading = ShadingModel::Subsurface;
    a.ior = 1.54321;
    a.spectralCurve = {0.1f, 0.5f, 0.9f};
    a.thumbnailBytes = {0x00, 0x01, 0xFE, 0xFF, 0x42};
    a.author = "CyberAlien";
    a.custom = std::string("pbr_v2");
    a.scalars = {{"roughness", 0.125}, {"anisotropy", 0.75}};
    a.flags["zeta"] = 3;
    a.flags["alpha"] = 1;
    a.flags["beta"] = 2;
    auto sphere = std::make_unique<JsonPolySphere>();
    sphere->radius = 4.5;
    a.collider = std::move(sphere);

    MaterialPreset b;
    b.displayName = a.displayName;
    b.shading = a.shading;
    b.ior = a.ior;
    b.spectralCurve = a.spectralCurve;
    b.thumbnailBytes = a.thumbnailBytes;
    b.author = a.author;
    b.custom = a.custom;
    b.scalars = a.scalars;
    // Different insertion order for unordered_map -> must still produce identical JSON!
    b.flags["beta"] = 2;
    b.flags["zeta"] = 3;
    b.flags["alpha"] = 1;
    auto sphereB = std::make_unique<JsonPolySphere>();
    sphereB->radius = 4.5;
    b.collider = std::move(sphereB);

    JsonWriteOptions jwOpts;
    jwOpts.typeRegistry = &reg;
    auto jsonA = JsonWriter::writeToString(a, jwOpts);
    auto jsonB = JsonWriter::writeToString(b, jwOpts);
    CYKIVE_CHECK(ctx, jsonA.isOk());
    CYKIVE_CHECK(ctx, jsonB.isOk());
    CYKIVE_CHECK_EQ(ctx, jsonA.value(), jsonB.value());
    CYKIVE_CHECK(ctx, jsonA.value().find("\"Subsurface\"") != std::string::npos);

    // Keys must be deterministically sorted ("alpha" before "beta" before "zeta").
    const size_t posAlpha = jsonA.value().find("\"alpha\"");
    const size_t posBeta = jsonA.value().find("\"beta\"");
    const size_t posZeta = jsonA.value().find("\"zeta\"");
    CYKIVE_CHECK(ctx, posAlpha != std::string::npos && posAlpha < posBeta && posBeta < posZeta);

    JsonReadOptions jrOpts;
    jrOpts.typeRegistry = &reg;
    auto parsed = JsonReader::readFromString<MaterialPreset>(jsonA.value(), jrOpts);
    CYKIVE_CHECK(ctx, parsed.isOk());
    if (parsed) {
        const auto& p = parsed.value();
        CYKIVE_CHECK_EQ(ctx, p.displayName, a.displayName);
        CYKIVE_CHECK_EQ(ctx, p.shading, a.shading);
        CYKIVE_CHECK(ctx, std::abs(p.ior - a.ior) < 1e-12);
        CYKIVE_CHECK(ctx, p.spectralCurve == a.spectralCurve);
        CYKIVE_CHECK(ctx, p.thumbnailBytes == a.thumbnailBytes);
        CYKIVE_CHECK(ctx, p.author == a.author);
        CYKIVE_CHECK(ctx, p.custom == a.custom);
        CYKIVE_CHECK(ctx, p.scalars == a.scalars);
        CYKIVE_CHECK(ctx, p.flags == a.flags);
        auto* sp = dynamic_cast<JsonPolySphere*>(p.collider.get());
        CYKIVE_CHECK(ctx, sp != nullptr);
        if (sp != nullptr) {
            CYKIVE_CHECK(ctx, std::abs(sp->radius - 4.5) < 1e-12);
        }
    }

    // Binary -> JSON -> Binary bit-for-bit identical round-trip (typed).
    WriteOptions bwOpts;
    bwOpts.typeRegistry = &reg;
    ReadOptions brOpts;
    brOpts.typeRegistry = &reg;

    auto bin1 = BinaryWriter::writeDocument(a, bwOpts);
    CYKIVE_CHECK(ctx, bin1.isOk());
    if (bin1) {
        auto midJson = convertBinaryToJson<MaterialPreset>(bin1.value(), brOpts, jwOpts);
        CYKIVE_CHECK(ctx, midJson.isOk());
        if (midJson) {
            auto bin2 = convertJsonToBinary<MaterialPreset>(midJson.value(), jrOpts, bwOpts);
            CYKIVE_CHECK(ctx, bin2.isOk());
            if (bin2) {
                CYKIVE_CHECK(ctx, bin1.value() == bin2.value());
            }
        }
    }

    // Dynamic schema-agnostic Binary -> JSON -> Binary bit-for-bit identical round-trip!
    WriteOptions selfDescOpts = bwOpts;
    selfDescOpts.embedSchema = true;
    auto selfBin1 = BinaryWriter::writeDocument(a, selfDescOpts);
    CYKIVE_CHECK(ctx, selfBin1.isOk());
    if (selfBin1) {
        auto dynJson = convertDynamicBinaryToJson(selfBin1.value());
        CYKIVE_CHECK(ctx, dynJson.isOk());
        if (dynJson) {
            auto selfBin2 = convertDynamicJsonToBinary(dynJson.value());
            CYKIVE_CHECK(ctx, selfBin2.isOk());
            if (selfBin2) {
                CYKIVE_CHECK(ctx, selfBin1.value() == selfBin2.value());
            }
        }
    }
}

void testAliasesAndJsonc(test::TestContext& ctx) {
    // Old JSON using legacy field aliases ("mat_name", "refractionIndex") + JSONC comments & trailing comma.
    const std::string legacyJsonc = R"({
        // Legacy preset written by an older editor
        "mat_name": "LegacyGlass",
        /* Inline comment */
        "refractionIndex": 1.333,
        "shading": 1,
        "spectralCurve": [0.25, 0.75,],
    })";

    // Strict JSON must reject comments.
    auto strictFail = JsonReader::readFromString<MaterialPreset>(legacyJsonc);
    CYKIVE_CHECK_EQ(ctx, strictFail.status().code, ErrorCode::JsonParseError);

    // JSONC mode must accept comments, trailing commas, and field aliases!
    JsonReadOptions jsoncOpts;
    jsoncOpts.allowComments = true;
    jsoncOpts.allowTrailingCommas = true;
    auto okRes = JsonReader::readFromString<MaterialPreset>(legacyJsonc, jsoncOpts);
    CYKIVE_CHECK(ctx, okRes.isOk());
    if (okRes) {
        CYKIVE_CHECK_EQ(ctx, okRes.value().displayName, std::string("LegacyGlass"));
        CYKIVE_CHECK(ctx, std::abs(okRes.value().ior - 1.333) < 1e-12);
        CYKIVE_CHECK_EQ(ctx, okRes.value().shading, ShadingModel::OpenPBR);
        CYKIVE_CHECK_EQ(ctx, okRes.value().spectralCurve.size(), size_t(2));
    }
}

void testJsonMigrationChainV1ToV4(test::TestContext& ctx) {
    MigrationRegistry migrations;
    (void)migrations.addMigration<CameraV1, CameraV2>([](const CameraV1& v1, CameraV2& v2) {
        constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
        v2.fovRad = static_cast<double>(v1.fovDeg) * kDegToRad;
        v2.nearClip = static_cast<double>(v1.nearClip);
        v2.farClip = 2500.0;
    });
    (void)migrations.addMigration<CameraV2, CameraV3>([](const CameraV2& v2, CameraV3& v3) {
        v3.fovRad = v2.fovRad;
        v3.nearClip = v2.nearClip;
        v3.farClip = v2.farClip;
        v3.reverseZ = true;
    });
    (void)migrations.addMigration<CameraV3, CameraV4>([](const CameraV3& v3, CameraV4& v4) {
        v4.fovRad = v3.fovRad;
        v4.nearClip = v3.nearClip;
        v4.farClip = v3.farClip;
        v4.reverseZ = v3.reverseZ;
        v4.projection = "Perspective";
    });
    migrations.attachJsonDecoder<CameraV1>();
    migrations.attachJsonDecoder<CameraV2>();
    migrations.attachJsonDecoder<CameraV3>();
    CYKIVE_CHECK(ctx, migrations.validate().isOk());

    const std::string oldV1Json = R"({
        "__type": "cyngine.Camera",
        "__version": 1,
        "fovDeg": 90.0,
        "nearClip": 0.25
    })";

    JsonReadOptions opts;
    opts.migrations = &migrations;
    auto cam4Res = JsonReader::readFromString<CameraV4>(oldV1Json, opts);
    CYKIVE_CHECK(ctx, cam4Res.isOk());
    if (cam4Res) {
        const auto& c = cam4Res.value();
        constexpr double kHalfPi = 3.14159265358979323846 * 0.5;
        CYKIVE_CHECK(ctx, std::abs(c.fovRad - kHalfPi) < 1e-6);
        CYKIVE_CHECK(ctx, std::abs(c.nearClip - 0.25) < 1e-6);
        CYKIVE_CHECK(ctx, std::abs(c.farClip - 2500.0) < 1e-6);
        CYKIVE_CHECK_EQ(ctx, c.reverseZ, true);
        CYKIVE_CHECK_EQ(ctx, c.projection, std::string("Perspective"));
    }
}

void testAuditVariantNumericAndNonFiniteFloats(test::TestContext& ctx) {
    // Audit #3: std::variant<int32_t, std::vector<int32_t>> containing {1, 2, 3} in BOTH Binary and JSON!
    {
        AuditVariantNumericDoc src;
        src.var = std::vector<int32_t>{1, 2, 3};
        src.smallU8 = 200;
        src.bigI64 = -1234567890123LL;

        auto bin = BinaryWriter::writeDocument(src);
        CYKIVE_CHECK(ctx, bin.isOk());
        auto fromBin = BinaryReader::readDocument<AuditVariantNumericDoc>(bin.value());
        CYKIVE_CHECK(ctx, fromBin.isOk());
        if (fromBin) {
            CYKIVE_CHECK(ctx, std::holds_alternative<std::vector<int32_t>>(fromBin.value().var));
            if (auto* v = std::get_if<std::vector<int32_t>>(&fromBin.value().var)) {
                CYKIVE_CHECK(ctx, (*v == std::vector<int32_t>{1, 2, 3}));
            }
        }

        auto js = JsonWriter::writeToString(src);
        CYKIVE_CHECK(ctx, js.isOk());
        auto fromJs = JsonReader::readFromString<AuditVariantNumericDoc>(js.value());
        CYKIVE_CHECK(ctx, fromJs.isOk());
        if (fromJs) {
            CYKIVE_CHECK(ctx, std::holds_alternative<std::vector<int32_t>>(fromJs.value().var));
            if (auto* v = std::get_if<std::vector<int32_t>>(&fromJs.value().var)) {
                CYKIVE_CHECK(ctx, (*v == std::vector<int32_t>{1, 2, 3}));
            }
        }
    }

    // Audit #4: Numeric bounds checking (300 -> uint8_t rejected, 1e100 -> int64_t rejected without UB).
    {
        auto u8Overflow = JsonReader::readFromString<AuditVariantNumericDoc>(R"({"smallU8": 300})");
        CYKIVE_CHECK_EQ(ctx, u8Overflow.status().code, ErrorCode::TypeMismatch);

        auto i64Ub = JsonReader::readFromString<AuditVariantNumericDoc>(R"({"bigI64": 1e100})");
        CYKIVE_CHECK_EQ(ctx, i64Ub.status().code, ErrorCode::TypeMismatch);

        auto f32Overflow = JsonReader::readFromString<AuditVariantNumericDoc>(R"({"f32": 1e300})");
        CYKIVE_CHECK_EQ(ctx, f32Overflow.status().code, ErrorCode::TypeMismatch);

        auto nullFloat = JsonReader::readFromString<AuditVariantNumericDoc>(R"({"f64": null})");
        CYKIVE_CHECK_EQ(ctx, nullFloat.status().code, ErrorCode::TypeMismatch);
    }

    // Audit #5 (JSON): __type mismatch rejected.
    {
        auto wrongType = JsonReader::readFromString<AuditVariantNumericDoc>(
            R"({"__type": "wrong.OtherType", "smallU8": 1})");
        CYKIVE_CHECK_EQ(ctx, wrongType.status().code, ErrorCode::TypeMismatch);
    }

    // Audit #7: Non-finite floats (+Inf, -Inf, NaN) preserve exact values losslessly in JSON,
    // and strict allowNonFiniteFloats=false returns an explicit error instead of silent null/0.
    {
        AuditVariantNumericDoc infDoc;
        infDoc.f32 = std::numeric_limits<float>::infinity();
        infDoc.f64 = -std::numeric_limits<double>::infinity();

        auto jsInf = JsonWriter::writeToString(infDoc);
        CYKIVE_CHECK(ctx, jsInf.isOk());
        auto rtInf = JsonReader::readFromString<AuditVariantNumericDoc>(jsInf.value());
        CYKIVE_CHECK(ctx, rtInf.isOk());
        if (rtInf) {
            CYKIVE_CHECK(ctx, std::isinf(rtInf.value().f32) && rtInf.value().f32 > 0.0f);
            CYKIVE_CHECK(ctx, std::isinf(rtInf.value().f64) && rtInf.value().f64 < 0.0);
        }

        // Lossless Binary -> JSON -> Binary round-trip with +Inf, -Inf, and NaN!
        AuditVariantNumericDoc nanDoc;
        nanDoc.f32 = std::numeric_limits<float>::quiet_NaN();
        nanDoc.f64 = std::numeric_limits<double>::infinity();
        auto bin1 = BinaryWriter::writeDocument(nanDoc).value();
        auto midJs = convertBinaryToJson<AuditVariantNumericDoc>(bin1).value();
        auto bin2 = convertJsonToBinary<AuditVariantNumericDoc>(midJs).value();
        CYKIVE_CHECK(ctx, bin1 == bin2);

        // Strict mode rejects non-finite floats explicitly.
        JsonWriteOptions strictOpts;
        strictOpts.allowNonFiniteFloats = false;
        auto strictFail = JsonWriter::writeToString(infDoc, strictOpts);
        CYKIVE_CHECK_EQ(ctx, strictFail.status().code, ErrorCode::InvalidArgument);
    }
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Audit regressions: integer literal overflow, struct vs map object limits, nested optionals,
// UTF-8 validation, dynamic JSON -> binary wire type validation.
// ---------------------------------------------------------------------------------------------
namespace {

struct RegressBigInts {
    int64_t big = 0;
    uint64_t ubig = 0;
    double d = 0.0;
};

struct RegressStringMap {
    std::map<std::string, int32_t> m;
};

struct RegressOneField {
    int32_t v = 0;
};

struct RegressNestedOptional {
    std::optional<std::optional<int32_t>> absent;
    std::optional<std::optional<int32_t>> engagedEmpty;
    std::optional<std::optional<int32_t>> engagedValue;
    std::optional<int32_t> single;
    std::optional<int32_t> singleEmpty;
    std::optional<std::optional<std::map<std::string, int32_t>>> trickyMap;
    std::optional<std::optional<std::optional<int32_t>>> triple;

    bool operator==(const RegressNestedOptional&) const = default;
};

struct RegressText {
    std::string s;
};

struct RegressStringSeq {
    std::vector<std::string> v;
};

struct RegressMapOptional {
    std::map<int32_t, std::string> m;
    std::optional<int32_t> o;
    double d = 0.0;
};

} // namespace

namespace cykive {

template <>
struct TypeSchema<RegressBigInts> {
    static constexpr std::string_view kTypeName = "regress.BigInts";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("big", &RegressBigInts::big);
        s.template field<2>("ubig", &RegressBigInts::ubig);
        s.template field<3>("d", &RegressBigInts::d);
    }
};

template <>
struct TypeSchema<RegressStringMap> {
    static constexpr std::string_view kTypeName = "regress.StringMap";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("m", &RegressStringMap::m);
    }
};

template <>
struct TypeSchema<RegressOneField> {
    static constexpr std::string_view kTypeName = "regress.OneField";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("v", &RegressOneField::v);
    }
};

template <>
struct TypeSchema<RegressNestedOptional> {
    static constexpr std::string_view kTypeName = "regress.NestedOptional";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("absent", &RegressNestedOptional::absent);
        s.template field<2>("engagedEmpty", &RegressNestedOptional::engagedEmpty);
        s.template field<3>("engagedValue", &RegressNestedOptional::engagedValue);
        s.template field<4>("single", &RegressNestedOptional::single);
        s.template field<5>("singleEmpty", &RegressNestedOptional::singleEmpty);
        s.template field<6>("trickyMap", &RegressNestedOptional::trickyMap);
        s.template field<7>("triple", &RegressNestedOptional::triple);
    }
};

template <>
struct TypeSchema<RegressText> {
    static constexpr std::string_view kTypeName = "regress.Text";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("s", &RegressText::s);
    }
};

template <>
struct TypeSchema<RegressStringSeq> {
    static constexpr std::string_view kTypeName = "regress.StringSeq";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("v", &RegressStringSeq::v);
    }
};

template <>
struct TypeSchema<RegressMapOptional> {
    static constexpr std::string_view kTypeName = "regress.MapOptional";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("m", &RegressMapOptional::m);
        s.template field<2>("o", &RegressMapOptional::o);
        s.template field<3>("d", &RegressMapOptional::d);
    }
};

} // namespace cykive

namespace {

void testJsonIntegerLiteralOverflow(test::TestContext& ctx) {
    // Below INT64_MIN: was silently clamped to INT64_MIN.
    auto below = JsonReader::readFromString<RegressBigInts>(R"({"big":-9223372036854775809})");
    CYKIVE_CHECK(ctx, !below.isOk());
    CYKIVE_CHECK(ctx, below.status().code == ErrorCode::TypeMismatch);
    auto farBelow = JsonReader::readFromString<RegressBigInts>(R"({"big":-9223372036854776832})");
    CYKIVE_CHECK(ctx, !farBelow.isOk());

    auto minOk = JsonReader::readFromString<RegressBigInts>(R"({"big":-9223372036854775808})");
    CYKIVE_CHECK(ctx, minOk.isOk() && minOk.value().big == (std::numeric_limits<int64_t>::min)());

    // Above UINT64_MAX.
    auto above = JsonReader::readFromString<RegressBigInts>(R"({"ubig":18446744073709551616})");
    CYKIVE_CHECK(ctx, !above.isOk());
    auto aboveSigned = JsonReader::readFromString<RegressBigInts>(R"({"big":18446744073709551616})");
    CYKIVE_CHECK(ctx, !aboveSigned.isOk());
    auto maxOk = JsonReader::readFromString<RegressBigInts>(R"({"ubig":18446744073709551615})");
    CYKIVE_CHECK(ctx, maxOk.isOk() && maxOk.value().ubig == (std::numeric_limits<uint64_t>::max)());

    // Floating-point targets still accept huge integer literals (nearest double).
    auto asDouble = JsonReader::readFromString<RegressBigInts>(R"({"d":-9223372036854775809})");
    CYKIVE_CHECK(ctx, asDouble.isOk() && asDouble.value().d == -9223372036854775808.0);
    auto hugeDouble = JsonReader::readFromString<RegressBigInts>(R"({"d":100000000000000000000000})");
    CYKIVE_CHECK(ctx, hugeDouble.isOk() && hugeDouble.value().d == 1e23);

    // Exponent forms are floats, not overflowed integer literals.
    auto expForm = JsonReader::readFromString<RegressBigInts>(R"({"big":-9.2233720368547758e18})");
    CYKIVE_CHECK(ctx, expForm.isOk() && expForm.value().big == (std::numeric_limits<int64_t>::min)());
}

void testJsonStructVsMapObjectLimits(test::TestContext& ctx) {
    // A string-keyed map larger than maxStructFields (65535) used to write but fail to read.
    RegressStringMap big;
    for (int32_t i = 0; i < 70000; ++i) {
        big.m["k" + std::to_string(i)] = i;
    }
    JsonWriteOptions compact;
    compact.pretty = false;
    auto js = JsonWriter::writeToString(big, compact);
    CYKIVE_CHECK(ctx, js.isOk());
    if (js.isOk()) {
        auto back = JsonReader::readFromString<RegressStringMap>(js.value());
        CYKIVE_CHECK(ctx, back.isOk());
        if (back.isOk()) {
            CYKIVE_CHECK_EQ(ctx, back.value().m.size(), size_t{70000});
            CYKIVE_CHECK(ctx, back.value().m == big.m);
        }
    }

    // maxStructFields applies to struct objects (metadata keys excluded) ...
    JsonReadOptions strict;
    strict.limits.maxStructFields = 2;
    auto tooMany = JsonReader::readFromString<RegressOneField>(
        R"({"__type":"regress.OneField","__version":1,"v":1,"x":2,"y":3})", strict);
    CYKIVE_CHECK(ctx, !tooMany.isOk() && tooMany.status().code == ErrorCode::LimitExceeded);
    auto withinLimit = JsonReader::readFromString<RegressOneField>(
        R"({"__type":"regress.OneField","__version":1,"v":1,"x":2})", strict);
    CYKIVE_CHECK(ctx, withinLimit.isOk() && withinLimit.value().v == 1);
    // ... but not to maps.
    auto mapOk = JsonReader::readFromString<RegressStringMap>(R"({"m":{"a":1,"b":2,"c":3,"d":4}})", strict);
    CYKIVE_CHECK(ctx, mapOk.isOk() && mapOk.value().m.size() == 4);
    // Maps honour maxSequenceElements.
    JsonReadOptions smallSeq;
    smallSeq.limits.maxSequenceElements = 3;
    auto mapTooBig = JsonReader::readFromString<RegressStringMap>(R"({"m":{"a":1,"b":2,"c":3,"d":4}})", smallSeq);
    CYKIVE_CHECK(ctx, !mapTooBig.isOk() && mapTooBig.status().code == ErrorCode::LimitExceeded);
}

void testJsonNestedOptionalRoundTrip(test::TestContext& ctx) {
    RegressNestedOptional in;
    in.absent = std::nullopt;
    in.engagedEmpty.emplace(std::nullopt);
    in.engagedValue.emplace(5);
    in.single = 7;
    in.singleEmpty = std::nullopt;
    in.trickyMap.emplace(std::map<std::string, int32_t>{{"__some", 1}});
    in.triple.emplace(std::optional<std::optional<int32_t>>{std::optional<int32_t>{}});

    JsonWriteOptions opts;
    opts.pretty = false;
    opts.includeTypeMetadata = false;
    auto js = JsonWriter::writeToString(in, opts);
    CYKIVE_CHECK(ctx, js.isOk());
    if (!js.isOk()) {
        return;
    }
    const std::string& text = js.value();
    // Single-level optionals and engaged nested values keep the historical encoding.
    CYKIVE_CHECK(ctx, text.find(R"("single":7)") != std::string::npos);
    CYKIVE_CHECK(ctx, text.find(R"("singleEmpty":null)") != std::string::npos);
    CYKIVE_CHECK(ctx, text.find(R"("absent":null)") != std::string::npos);
    CYKIVE_CHECK(ctx, text.find(R"("engagedValue":5)") != std::string::npos);
    // Engaged-but-empty nested optional is distinguishable from a disengaged one.
    CYKIVE_CHECK(ctx, text.find(R"("engagedEmpty":{"__some":null})") != std::string::npos);

    auto back = JsonReader::readFromString<RegressNestedOptional>(text);
    CYKIVE_CHECK(ctx, back.isOk());
    if (back.isOk()) {
        const auto& out = back.value();
        CYKIVE_CHECK(ctx, !out.absent.has_value());
        CYKIVE_CHECK(ctx, out.engagedEmpty.has_value() && !out.engagedEmpty->has_value());
        CYKIVE_CHECK(ctx, out.engagedValue.has_value() && out.engagedValue->has_value() && **out.engagedValue == 5);
        CYKIVE_CHECK(ctx, out.trickyMap.has_value() && out.trickyMap->has_value() &&
                              (*out.trickyMap)->size() == 1 && (*out.trickyMap)->at("__some") == 1);
        CYKIVE_CHECK(ctx, out.triple.has_value() && out.triple->has_value() && !(*out.triple)->has_value());
        CYKIVE_CHECK(ctx, out == in);
    }

    // Legacy JSON (unwrapped engaged value) still reads.
    auto legacy = JsonReader::readFromString<RegressNestedOptional>(R"({"engagedValue":9})");
    CYKIVE_CHECK(ctx, legacy.isOk() && legacy.value().engagedValue.has_value() &&
                          legacy.value().engagedValue->has_value() && **legacy.value().engagedValue == 9);

    // Binary round-trip agrees.
    auto bin = BinaryWriter::writeDocument(in);
    CYKIVE_CHECK(ctx, bin.isOk());
    if (bin.isOk()) {
        auto binBack = BinaryReader::readDocument<RegressNestedOptional>(bin.value());
        CYKIVE_CHECK(ctx, binBack.isOk() && binBack.value() == in);
    }
}

void testJsonUtf8Validation(test::TestContext& ctx) {
    const auto parseFails = [](std::string_view text) {
        auto r = JsonReader::parseJson(text);
        return !r.isOk() && r.status().code == ErrorCode::JsonParseError;
    };
    CYKIVE_CHECK(ctx, parseFails("\"\xC3\x28\""));         // bad continuation
    CYKIVE_CHECK(ctx, parseFails("\"\xC0\xAF\""));         // overlong '/'
    CYKIVE_CHECK(ctx, parseFails("\"\xE0\x80\xAF\""));     // overlong 3-byte
    CYKIVE_CHECK(ctx, parseFails("\"\xED\xA0\x80\""));     // encoded surrogate U+D800
    CYKIVE_CHECK(ctx, parseFails("\"\xF4\x90\x80\x80\"")); // > U+10FFFF
    CYKIVE_CHECK(ctx, parseFails("\"\xE2\x82\""));         // truncated
    CYKIVE_CHECK(ctx, parseFails("\"\xFF\""));
    CYKIVE_CHECK(ctx, parseFails("{\"\x80\":1}"));          // keys are validated too
    // Build the backslash-u escapes at runtime (MSVC rejects surrogate UCNs even in raw literals).
    const std::string esc(1, static_cast<char>(0x5C));
    CYKIVE_CHECK(ctx, parseFails("\"" + esc + "uD800\""));            // lone high surrogate
    CYKIVE_CHECK(ctx, parseFails("\"" + esc + "uD800x\""));
    CYKIVE_CHECK(ctx, parseFails("\"" + esc + "uD800" + esc + "u0041\""));  // high + non-low
    CYKIVE_CHECK(ctx, parseFails("\"" + esc + "uDC00\""));            // lone low surrogate

    auto pair = JsonReader::parseJson("\"" + esc + "uD83D" + esc + "uDE00\"");
    CYKIVE_CHECK(ctx, pair.isOk() && pair.value().asString() != nullptr &&
                          *pair.value().asString() == "\xF0\x9F\x98\x80");
    auto raw = JsonReader::parseJson("\"caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80\"");
    CYKIVE_CHECK(ctx, raw.isOk() && raw.value().asString() != nullptr &&
                          *raw.value().asString() == "caf\xC3\xA9 \xE2\x82\xAC \xF0\x9F\x98\x80");

    CYKIVE_CHECK(ctx, isValidUtf8("plain ascii"));
    CYKIVE_CHECK(ctx, isValidUtf8("\xEF\xBF\xBD"));
    CYKIVE_CHECK(ctx, !isValidUtf8("\xED\xBF\xBF"));

    // Typed writer refuses to emit invalid UTF-8 ...
    RegressText bad;
    bad.s = std::string("ok\xFF");
    auto badJson = JsonWriter::writeToString(bad);
    CYKIVE_CHECK(ctx, !badJson.isOk() && badJson.status().code == ErrorCode::InvalidArgument);
    RegressStringMap badKey;
    badKey.m[std::string("\xC0")] = 1;
    CYKIVE_CHECK(ctx, !JsonWriter::writeToString(badKey).isOk());
    RegressText good;
    good.s = "caf\xC3\xA9";
    auto goodJson = JsonWriter::writeToString(good);
    CYKIVE_CHECK(ctx, goodJson.isOk());
    if (goodJson.isOk()) {
        auto goodBack = JsonReader::readFromString<RegressText>(goodJson.value());
        CYKIVE_CHECK(ctx, goodBack.isOk() && goodBack.value().s == good.s);
    }
    // ... and the raw formatter never produces invalid JSON text.
    const std::string formatted = JsonWriter::formatJson(JsonValue(std::string("a\xFF" "b")));
    CYKIVE_CHECK(ctx, isValidUtf8(formatted));
    CYKIVE_CHECK(ctx, JsonReader::parseJson(formatted).isOk());

    // Dynamic JSON of a std::string holding bytes that are not UTF-8 falls back to base64.
    RegressText binaryText;
    binaryText.s = std::string("\xFF\x00\xFE", 3);
    WriteOptions wo;
    wo.embedSchema = true;
    auto bin = BinaryWriter::writeDocument(binaryText, wo);
    CYKIVE_CHECK(ctx, bin.isOk());
    if (bin.isOk()) {
        auto dyn = convertDynamicBinaryToJson(bin.value());
        CYKIVE_CHECK(ctx, dyn.isOk() && isValidUtf8(dyn.value()));
        if (dyn.isOk()) {
            auto rebuilt = convertDynamicJsonToBinary(dyn.value());
            CYKIVE_CHECK(ctx, rebuilt.isOk());
            if (rebuilt.isOk()) {
                auto typed = BinaryReader::readDocument<RegressText>(rebuilt.value());
                CYKIVE_CHECK(ctx, typed.isOk() && typed.value().s == binaryText.s);
            }
        }
    }
}

// Finds the DynamicNode JSON object of field `name` inside a struct node.
JsonObject* findDynamicField(JsonObject& structNode, std::string_view name) {
    auto fIt = structNode.find("fields");
    if (fIt == structNode.end() || fIt->second.asArray() == nullptr) {
        return nullptr;
    }
    for (auto& f : *fIt->second.asArray()) {
        JsonObject* fo = f.asObject();
        if (fo == nullptr) continue;
        auto nIt = fo->find("name");
        if (nIt != fo->end() && nIt->second.asString() != nullptr && *nIt->second.asString() == name) {
            return fo->find("value")->second.asObject();
        }
    }
    return nullptr;
}

void testDynamicJsonWireTypeValidation(test::TestContext& ctx) {
    WriteOptions wo;
    wo.embedSchema = true;

    // R7: a sequence<string> whose first element is tampered into a Fixed64 used to convert fine and
    // then be decoded by the typed reader with the wrong layout.
    RegressStringSeq seq{{"aaaa", "bbbb"}};
    auto seqBin = BinaryWriter::writeDocument(seq, wo);
    CYKIVE_CHECK(ctx, seqBin.isOk());
    auto mapBin = BinaryWriter::writeDocument(RegressMapOptional{{{1, "one"}, {2, "two"}}, 5, 2.5}, wo);
    CYKIVE_CHECK(ctx, mapBin.isOk());
    if (!seqBin.isOk() || !mapBin.isOk()) {
        return;
    }

    auto seqDoc = DynamicDocument::readFromBytes(seqBin.value());
    auto mapDoc = DynamicDocument::readFromBytes(mapBin.value());
    CYKIVE_CHECK(ctx, seqDoc.isOk() && mapDoc.isOk());
    if (!seqDoc.isOk() || !mapDoc.isOk()) {
        return;
    }
    auto seqJson = dynamicDocumentToJsonValue(seqDoc.value());
    auto mapJson = dynamicDocumentToJsonValue(mapDoc.value());
    CYKIVE_CHECK(ctx, seqJson.isOk() && mapJson.isOk());
    if (!seqJson.isOk() || !mapJson.isOk()) {
        return;
    }

    // Untampered: exact round trip (binary -> dynamic JSON -> binary -> dynamic JSON).
    {
        const std::string text = JsonWriter::formatJson(seqJson.value());
        auto rebuilt = convertDynamicJsonToBinary(text);
        CYKIVE_CHECK(ctx, rebuilt.isOk());
        if (rebuilt.isOk()) {
            auto typed = BinaryReader::readDocument<RegressStringSeq>(rebuilt.value());
            CYKIVE_CHECK(ctx, typed.isOk() && typed.value().v == seq.v);
            auto again = convertDynamicBinaryToJson(rebuilt.value());
            CYKIVE_CHECK(ctx, again.isOk() && again.value() == text);
        }
    }

    using Mutator = void (*)(JsonObject& root);
    const auto expectRejected = [&](const JsonValue& base, Mutator mutate, const char* label) {
        JsonValue copy = base;
        JsonObject* top = copy.asObject();
        JsonObject* root = top != nullptr ? top->find("root")->second.asObject() : nullptr;
        if (root == nullptr) {
            CYKIVE_CHECK(ctx, root != nullptr);
            return;
        }
        mutate(*root);
        auto res = convertDynamicJsonToBinary(JsonWriter::formatJson(copy));
        if (res.isOk() || res.status().code != ErrorCode::InvalidFormat) {
            std::cerr << "[detail] tamper case not rejected with InvalidFormat: " << label << "\n";
        }
        CYKIVE_CHECK(ctx, !res.isOk() && res.status().code == ErrorCode::InvalidFormat);
    };

    expectRejected(seqJson.value(), [](JsonObject& root) {
        JsonObject* v = findDynamicField(root, "v");
        JsonObject& first = *(*v)["elements"].asArray()->front().asObject();
        first.clear();
        first["wt"] = JsonValue(uint64_t{3});
        first["v"] = JsonValue(1.5);
    }, "sequence element wt");
    expectRejected(seqJson.value(), [](JsonObject& root) {
        JsonObject* v = findDynamicField(root, "v");
        (*v)["elemWt"] = JsonValue(uint64_t{0});
    }, "sequence elemWt");
    expectRejected(mapJson.value(), [](JsonObject& root) {
        JsonObject* m = findDynamicField(root, "m");
        JsonObject& k = *(*(*m)["entries"].asArray()->front().asObject())["k"].asObject();
        k.clear();
        k["wt"] = JsonValue(uint64_t{0});
        k["v"] = JsonValue(uint64_t{1});
    }, "map key wt");
    expectRejected(mapJson.value(), [](JsonObject& root) {
        JsonObject* m = findDynamicField(root, "m");
        JsonObject& v = *(*(*m)["entries"].asArray()->front().asObject())["v"].asObject();
        v.clear();
        v["wt"] = JsonValue(uint64_t{1});
        v["v"] = JsonValue(int64_t{-1});
    }, "map value wt");
    expectRejected(mapJson.value(), [](JsonObject& root) {
        JsonObject* o = findDynamicField(root, "o");
        (*o)["innerWt"] = JsonValue(uint64_t{0});
    }, "optional innerWt");
    expectRejected(mapJson.value(), [](JsonObject& root) {
        JsonObject* o = findDynamicField(root, "o");
        (*o)["hasValue"] = JsonValue(uint64_t{1});
    }, "optional hasValue type");
    expectRejected(mapJson.value(), [](JsonObject& root) {
        JsonObject* d = findDynamicField(root, "d");
        (*d)["v"] = JsonValue(9.75);
    }, "Fixed64 v/bits mismatch");
    expectRejected(mapJson.value(), [](JsonObject& root) {
        JsonObject* d = findDynamicField(root, "d");
        (*d)["vk"] = JsonValue(uint64_t{12}); // String hint on a Fixed64
    }, "vk inconsistent with wt");
    expectRejected(mapJson.value(), [](JsonObject& root) {
        JsonObject* d = findDynamicField(root, "d");
        (*d)["vk"] = JsonValue(uint64_t{200});
    }, "vk out of range");
    expectRejected(mapJson.value(), [](JsonObject& root) {
        JsonArray& fields = *root["fields"].asArray();
        fields.push_back(fields.front());
    }, "duplicate field id");
    expectRejected(mapJson.value(), [](JsonObject& root) {
        JsonObject* m = findDynamicField(root, "m");
        JsonObject& v = *(*(*m)["entries"].asArray()->front().asObject())["v"].asObject();
        v["encoding"] = JsonValue("hex");
    }, "unknown bytes encoding");
    expectRejected(mapJson.value(), [](JsonObject& root) {
        root["typeId"] = JsonValue("not-a-number");
    }, "struct typeId type");
}

} // namespace

// ============================================================================================
// Streaming typed writer / pull typed reader: equivalence with the JsonValue tree reference.
// ============================================================================================

// Heap allocation counter (allocation-budget regression checks below).
static std::atomic<uint64_t> g_jsonTestAllocs{0};
// MSVC debug iterators allocate a "container proxy" for every std container, so exact budgets
// are only meaningful when iterator debugging is off (Release / RelWithDebInfo builds).
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL > 0
static constexpr bool kJsonExactBudgets = false;
#else
static constexpr bool kJsonExactBudgets = true;
#endif
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
// Every non-aligned form is replaced so that new/delete always pair up (sanitizers check it).
void* operator new(size_t n) {
    g_jsonTestAllocs.fetch_add(1, std::memory_order_relaxed);
    if (void* p = std::malloc(n != 0 ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](size_t n) { return ::operator new(n); }
void* operator new(size_t n, const std::nothrow_t&) noexcept {
    g_jsonTestAllocs.fetch_add(1, std::memory_order_relaxed);
    return std::malloc(n != 0 ? n : 1);
}
void* operator new[](size_t n, const std::nothrow_t& tag) noexcept { return ::operator new(n, tag); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete[](void* p, size_t) noexcept { std::free(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { std::free(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { std::free(p); }

namespace sj {

enum class Color : uint8_t { Red = 1, Green = 2, Blue = 200 }; // value 3 has no name
enum class Plain : int16_t { A = -5, B = 7 };                   // no EnumSchema: numbers

struct Leaf {
    int32_t a = 0;
    double b = 0.0;
    std::string tag;
};

struct SomeOnly { // its JSON (without metadata) is a single "__some" key
    int32_t some = 0;
};

struct DupNames { // two fields share the JSON key "dup" (tree: last write wins)
    int32_t x = 0;
    int32_t y = 0;
};

struct BaseFields {
    int32_t baseVal = 0;
};

struct DerivedFields : BaseFields {
    int32_t own = 0;
};

struct WithTransient {
    int32_t keep = 0;
    int32_t cache = 42;
};

struct Aliased {
    std::string name;
    int32_t hp = 0;
};

struct Empty {};

struct PolyBase {
    virtual ~PolyBase() = default;
};

struct PolyA : PolyBase {
    std::string s;
};

struct PolyB : PolyBase {
    std::optional<std::optional<int32_t>> oo;
};

struct PolyC : PolyBase { // custom tree-only codec (setPolymorphicJsonCodec)
    int32_t c = 0;
};

struct Rich {
    bool flag = false;
    int8_t i8 = 0;
    int32_t i32 = 0;
    int64_t i64 = 0;
    uint8_t u8 = 0;
    uint32_t u32 = 0;
    uint64_t u64 = 0;
    float f32 = 0.0f;
    double f64 = 0.0;
    std::string text;
    Color color = Color::Red;
    Plain plain = Plain::A;
    std::vector<uint8_t> bytes;
    std::vector<int32_t> ints;
    std::vector<Leaf> leaves;
    std::array<int16_t, 3> arr{};
    std::vector<std::vector<float>> nested;
    std::map<std::string, int32_t> smap;
    std::unordered_map<std::string, int32_t> ustr; // same type as MaterialPreset::flags
    std::unordered_map<int32_t, Leaf> umap;         // unordered, non-string keys
    std::map<int32_t, std::string> imap;
    std::optional<int32_t> oi;
    std::optional<std::optional<int32_t>> ooi;
    std::optional<std::unique_ptr<Leaf>> oup;
    std::optional<std::optional<SomeOnly>> oosome;
    std::optional<std::map<std::string, int32_t>> omap;
    std::variant<std::monostate, int32_t, std::string, Leaf, std::vector<int32_t>> var;
    std::unique_ptr<Leaf> up;
    std::unique_ptr<PolyBase> poly;
    std::shared_ptr<PolyBase> spoly;
    DupNames dup;
    DerivedFields derived;
    WithTransient tr;
    Aliased alias;
    SomeOnly someOnly;
    Empty empty;
};

struct EntityLite {
    uint32_t id = 0;
    std::string name;
    float x = 0.0f;
    float y = 0.0f;
    int32_t health = 100;
    std::vector<uint32_t> inventory;
};

struct WorldLite {
    std::string level;
    std::vector<EntityLite> entities;
};

} // namespace sj

namespace cykive {

template <>
struct EnumSchema<sj::Color> {
    static constexpr std::string_view kTypeName = "sj.Color";
    static std::vector<EnumEntry> entries() { return {{"Red", 1}, {"Green", 2}, {"Blue \"200\"", 200}}; }
};
template <>
struct TypeSchema<sj::Leaf> {
    static constexpr std::string_view kTypeName = "sj.Leaf";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("a", &sj::Leaf::a);
        s.template field<2>("b", &sj::Leaf::b).defaultValue(0.5);
        s.template field<3>("tag", &sj::Leaf::tag);
    }
};
template <>
struct TypeSchema<sj::SomeOnly> {
    static constexpr std::string_view kTypeName = "sj.SomeOnly";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { s.template field<1>("__some", &sj::SomeOnly::some); }
};
template <>
struct TypeSchema<sj::DupNames> {
    static constexpr std::string_view kTypeName = "sj.DupNames";
    static constexpr SchemaVersion kVersion = 2;
    static void describe(auto& s) {
        s.template field<1>("dup", &sj::DupNames::x);
        s.template field<2>("dup", &sj::DupNames::y);
    }
};
template <>
struct TypeSchema<sj::DerivedFields> {
    static constexpr std::string_view kTypeName = "sj.DerivedFields";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("own", &sj::DerivedFields::own);
        s.template field<2>("baseVal", &sj::DerivedFields::baseVal);
    }
};
template <>
struct TypeSchema<sj::WithTransient> {
    static constexpr std::string_view kTypeName = "sj.WithTransient";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("keep", &sj::WithTransient::keep).defaultValue(3);
        s.template field<2>("cache", &sj::WithTransient::cache).transient().defaultValue(7);
    }
};
template <>
struct TypeSchema<sj::Aliased> {
    static constexpr std::string_view kTypeName = "sj.Aliased";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("name", &sj::Aliased::name).alias("label").alias("title");
        s.template field<2>("hp", &sj::Aliased::hp).alias("hitPoints").defaultValue(9);
    }
};
template <>
struct TypeSchema<sj::Empty> {
    static constexpr std::string_view kTypeName = "sj.Empty";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto&) {}
};
template <>
struct TypeSchema<sj::PolyBase> {
    static constexpr std::string_view kTypeName = "sj.PolyBase";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto&) {}
};
template <>
struct TypeSchema<sj::PolyA> {
    static constexpr std::string_view kTypeName = "sj.PolyA";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<3>("s", &sj::PolyA::s);
    }
};
template <>
struct TypeSchema<sj::PolyB> {
    static constexpr std::string_view kTypeName = "sj.PolyB";
    static constexpr SchemaVersion kVersion = 3;
    static void describe(auto& s) {
        s.template field<3>("oo", &sj::PolyB::oo);
    }
};
template <>
struct TypeSchema<sj::PolyC> {
    static constexpr std::string_view kTypeName = "sj.PolyC";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<2>("c", &sj::PolyC::c);
    }
};
template <>
struct TypeSchema<sj::Rich> {
    static constexpr std::string_view kTypeName = "sj.Rich";
    static constexpr SchemaVersion kVersion = 4;
    static void describe(auto& s) {
        using R = sj::Rich;
        s.template field<1>("flag", &R::flag);
        s.template field<2>("i8", &R::i8);
        s.template field<4>("i32", &R::i32).defaultValue(-1);
        s.template field<5>("i64", &R::i64);
        s.template field<6>("u8", &R::u8);
        s.template field<8>("u32", &R::u32);
        s.template field<9>("u64", &R::u64);
        s.template field<10>("f32", &R::f32);
        s.template field<11>("f64", &R::f64);
        s.template field<12>("text", &R::text).defaultValue(std::string("default text value"));
        s.template field<13>("color", &R::color);
        s.template field<14>("plain", &R::plain);
        s.template field<15>("bytes", &R::bytes);
        s.template field<17>("ints", &R::ints);
        s.template field<18>("leaves", &R::leaves);
        s.template field<19>("arr", &R::arr);
        s.template field<20>("nested", &R::nested);
        s.template field<21>("smap", &R::smap);
        s.template field<22>("umap", &R::umap);
        s.template field<23>("ustr", &R::ustr);
        s.template field<24>("imap", &R::imap);
        s.template field<26>("oi", &R::oi);
        s.template field<27>("ooi", &R::ooi);
        s.template field<28>("oup", &R::oup);
        s.template field<29>("oosome", &R::oosome);
        s.template field<30>("omap", &R::omap);
        s.template field<31>("var", &R::var);
        s.template field<32>("up", &R::up);
        s.template field<34>("poly", &R::poly);
        s.template field<35>("spoly", &R::spoly);
        s.template field<36>("dup", &R::dup);
        s.template field<37>("derived", &R::derived);
        s.template field<38>("tr", &R::tr);
        s.template field<39>("alias", &R::alias);
        s.template field<40>("Upper", &R::someOnly); // sorts before "__type"
        s.template field<41>("empty", &R::empty);
    }
};
template <>
struct TypeSchema<sj::EntityLite> {
    static constexpr std::string_view kTypeName = "sj.EntityLite";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("id", &sj::EntityLite::id);
        s.template field<2>("name", &sj::EntityLite::name);
        s.template field<3>("x", &sj::EntityLite::x);
        s.template field<4>("y", &sj::EntityLite::y);
        s.template field<5>("health", &sj::EntityLite::health).defaultValue(100);
        s.template field<6>("inventory", &sj::EntityLite::inventory);
    }
};
template <>
struct TypeSchema<sj::WorldLite> {
    static constexpr std::string_view kTypeName = "sj.WorldLite";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("level", &sj::WorldLite::level);
        s.template field<2>("entities", &sj::WorldLite::entities);
    }
};

} // namespace cykive

namespace {

class SjRng {
public:
    explicit SjRng(uint64_t seed) : s_(seed) {}
    uint64_t next() {
        uint64_t z = (s_ += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31U);
    }
    size_t below(size_t n) { return n == 0 ? 0 : static_cast<size_t>(next() % n); }
    bool chance(unsigned percent) { return below(100) < percent; }

private:
    uint64_t s_;
};

std::string sjString(SjRng& r, bool allowInvalidUtf8) {
    static const char* const kPieces[] = {
        "a", "Z", "0", " ", "_", "key", "\"", "\\", "/", "\b", "\f", "\n", "\r", "\t", "\x01", "\x1f", "\x7f",
        "\xC3\xA9", "\xE2\x82\xAC", "\xF0\x9F\x98\x80", "\xEF\xBF\xBF", "__some", "__type", "{}", "[1,2]"};
    static const char* const kInvalid[] = {"\xC0\x80", "\xED\xA0\x80", "\xFF", "\x80", "\xE2\x82", "\xF4\x90\x80\x80"};
    std::string s;
    const size_t n = r.below(9);
    for (size_t i = 0; i < n; ++i) {
        if (allowInvalidUtf8 && r.chance(3)) {
            s += kInvalid[r.below(std::size(kInvalid))];
        } else {
            s += kPieces[r.below(std::size(kPieces))];
        }
    }
    if (r.chance(5)) s.append(20, 'x'); // beyond SSO
    return s;
}

double sjDouble(SjRng& r, bool allowNonFinite) {
    switch (r.below(allowNonFinite ? 14 : 11)) {
        case 0: return 0.0;
        case 1: return -0.0;
        case 2: return 1.5;
        case 3: return static_cast<double>(static_cast<int64_t>(r.next() % 2001) - 1000);
        case 4: return 1e300;
        case 5: return 5e-324;
        case 6: return 0.1;
        case 7: return 1e21;
        case 8: return 123456789012345678.0;
        case 9: return -2.5e-8;
        case 10: {
            uint64_t bits = r.next();
            double d = 0.0;
            std::memcpy(&d, &bits, sizeof d);
            return std::isfinite(d) ? d : 3.0;
        }
        case 11: return std::numeric_limits<double>::quiet_NaN();
        case 12: return std::numeric_limits<double>::infinity();
        default: return -std::numeric_limits<double>::infinity();
    }
}

float sjFloat(SjRng& r, bool allowNonFinite) {
    const double d = sjDouble(r, allowNonFinite);
    if (std::isfinite(d) && std::abs(d) > 1e38) return 3.25f;
    return static_cast<float>(d);
}

sj::Leaf sjLeaf(SjRng& r, bool invalid, bool nonFinite) {
    sj::Leaf l;
    l.a = static_cast<int32_t>(r.next());
    l.b = sjDouble(r, nonFinite);
    l.tag = sjString(r, invalid);
    return l;
}

sj::Rich sjRich(SjRng& r, bool invalid, bool nonFinite) {
    sj::Rich d;
    d.flag = r.chance(50);
    d.i8 = static_cast<int8_t>(r.next());
    d.i32 = static_cast<int32_t>(r.next());
    d.i64 = r.chance(10) ? (std::numeric_limits<int64_t>::min)() : static_cast<int64_t>(r.next());
    d.u8 = static_cast<uint8_t>(r.next());
    d.u32 = static_cast<uint32_t>(r.next());
    d.u64 = r.chance(10) ? (std::numeric_limits<uint64_t>::max)() : r.next();
    d.f32 = sjFloat(r, nonFinite);
    d.f64 = sjDouble(r, nonFinite);
    d.text = sjString(r, invalid);
    d.color = static_cast<sj::Color>(std::array<uint8_t, 4>{1, 2, 200, 3}[r.below(4)]);
    d.plain = r.chance(50) ? sj::Plain::A : sj::Plain::B;
    for (size_t i = r.below(6); i > 0; --i) d.bytes.push_back(static_cast<uint8_t>(r.next()));
    const size_t nInts = r.chance(10) ? 20 + r.below(30) : r.below(5); // >= 16 uses the count table
    for (size_t i = 0; i < nInts; ++i) d.ints.push_back(static_cast<int32_t>(r.next() % 1000));
    for (size_t i = r.below(3); i > 0; --i) d.leaves.push_back(sjLeaf(r, invalid, nonFinite));
    for (auto& a : d.arr) a = static_cast<int16_t>(r.next());
    for (size_t i = r.below(3); i > 0; --i) {
        std::vector<float> row;
        for (size_t j = r.below(3); j > 0; --j) row.push_back(sjFloat(r, nonFinite));
        d.nested.push_back(std::move(row));
    }
    for (size_t i = r.below(4); i > 0; --i) d.smap[sjString(r, invalid)] = static_cast<int32_t>(r.next());
    for (size_t i = r.below(3); i > 0; --i) d.umap[static_cast<int32_t>(r.next())] = sjLeaf(r, invalid, nonFinite);
    for (size_t i = r.below(4); i > 0; --i) d.ustr[sjString(r, invalid)] = static_cast<int32_t>(r.below(50));
    for (size_t i = r.below(3); i > 0; --i) d.imap[static_cast<int32_t>(r.next())] = sjString(r, invalid);
    if (r.chance(60)) d.oi = static_cast<int32_t>(r.next());
    switch (r.below(3)) {
        case 0: break;
        case 1: d.ooi.emplace(std::nullopt); break;
        default: d.ooi.emplace(static_cast<int32_t>(r.below(10))); break;
    }
    switch (r.below(3)) {
        case 0: break;
        case 1: d.oup.emplace(nullptr); break;
        default: d.oup.emplace(std::make_unique<sj::Leaf>(sjLeaf(r, invalid, nonFinite))); break;
    }
    switch (r.below(3)) {
        case 0: break;
        case 1: d.oosome.emplace(std::nullopt); break;
        default: d.oosome.emplace(sj::SomeOnly{static_cast<int32_t>(r.below(100))}); break;
    }
    if (r.chance(50)) {
        d.omap.emplace();
        if (r.chance(50)) (*d.omap)["__some"] = 1;
        if (r.chance(30)) (*d.omap)["k"] = 2;
    }
    switch (r.below(5)) {
        case 0: d.var = std::monostate{}; break;
        case 1: d.var = static_cast<int32_t>(r.next()); break;
        case 2: d.var = sjString(r, invalid); break;
        case 3: d.var = sjLeaf(r, invalid, nonFinite); break;
        default: d.var = std::vector<int32_t>{1, 2, static_cast<int32_t>(r.below(9))}; break;
    }
    if (r.chance(50)) d.up = std::make_unique<sj::Leaf>(sjLeaf(r, invalid, nonFinite));
    const auto makePoly = [&]() -> std::unique_ptr<sj::PolyBase> {
        switch (r.below(4)) {
            case 0: return nullptr;
            case 1: {
                auto p = std::make_unique<sj::PolyA>();
                p->s = sjString(r, invalid);
                return p;
            }
            case 2: {
                auto p = std::make_unique<sj::PolyB>();
                if (r.chance(50)) p->oo.emplace(std::nullopt);
                return p;
            }
            default: {
                auto p = std::make_unique<sj::PolyC>();
                p->c = static_cast<int32_t>(r.below(1000));
                return p;
            }
        }
    };
    d.poly = makePoly();
    d.spoly = makePoly();
    d.dup.x = static_cast<int32_t>(r.below(10));
    d.dup.y = static_cast<int32_t>(r.below(10));
    d.derived.baseVal = static_cast<int32_t>(r.next());
    d.derived.own = static_cast<int32_t>(r.next());
    d.tr.keep = static_cast<int32_t>(r.below(100));
    d.tr.cache = static_cast<int32_t>(r.below(100));
    d.alias.name = sjString(r, invalid);
    d.alias.hp = static_cast<int32_t>(r.below(100));
    d.someOnly.some = static_cast<int32_t>(r.below(100));
    return d;
}

void sjRegister(TypeRegistry& reg) {
    registerPolymorphicJson<sj::PolyBase, sj::PolyA>(reg);
    registerPolymorphicJson<sj::PolyBase, sj::PolyB>(reg);
    const TypeInfo& info = reg.registerDerived<sj::PolyBase, sj::PolyC>();
    // Tree-only codec: ignores streaming and uses writeStruct / currentPolymorphicJsonValue.
    reg.setPolymorphicJsonCodec(
        typeIdOf<sj::PolyBase>(),
        info.typeId,
        [](JsonWriter& writer, const void* basePtr) -> Status {
            const auto* d = dynamic_cast<const sj::PolyC*>(static_cast<const sj::PolyBase*>(basePtr));
            if (d == nullptr) return Status::error(ErrorCode::TypeMismatch, "PolyC write");
            auto res = writer.writeStruct(*d);
            return res ? Status::ok() : res.status();
        },
        [](JsonReader& reader, void* basePtr) -> Status {
            auto* d = dynamic_cast<sj::PolyC*>(static_cast<sj::PolyBase*>(basePtr));
            const JsonValue* v = reader.currentPolymorphicJsonValue();
            if (d == nullptr || v == nullptr) return Status::error(ErrorCode::TypeMismatch, "PolyC read");
            return reader.readStruct(*v, *d);
        });
}

bool sameStatus(const Status& a, const Status& b) {
    return a.code == b.code && a.message == b.message && a.path == b.path;
}

// Canonical text of a Rich object (tree writer), plus the transient field the writer skips.
std::string sjCanonical(const sj::Rich& d, const TypeRegistry& reg) {
    JsonWriteOptions o;
    o.pretty = false;
    o.typeRegistry = &reg;
    JsonWriter w(o);
    auto tree = w.writeStruct(d);
    if (!tree) return "<unwritable:" + tree.status().toString() + ">";
    return JsonWriter::formatJson(tree.value(), o) + "|cache=" + std::to_string(d.tr.cache);
}

void testStreamingWriterByteIdentity(test::TestContext& ctx, int scale, uint64_t seed) {
    TypeRegistry reg;
    sjRegister(reg);
    SjRng r(0xC0FFEEULL ^ seed);
    size_t compared = 0;
    size_t failuresCompared = 0;
    bool allIdentical = true;
    for (int it = 0; it < 300 * scale; ++it) {
        const bool invalid = r.chance(15);
        const bool nonFinite = r.chance(50);
        const sj::Rich doc = sjRich(r, invalid, nonFinite);
        for (int combo = 0; combo < 32; ++combo) {
            JsonWriteOptions o;
            o.pretty = (combo & 1) != 0;
            o.indentSpaces = std::array<int, 4>{0, 1, 2, 4}[static_cast<size_t>((combo >> 1) & 3)];
            o.includeTypeMetadata = (combo & 8) != 0;
            o.allowNonFiniteFloats = (combo & 16) != 0;
            o.typeRegistry = &reg;

            JsonWriter tree(o);
            auto treeRes = tree.writeStruct(doc);
            std::string streamed;
            const bool streamOk = JsonWriter::writeToStringStreamOnly(doc, streamed, o);
            auto full = JsonWriter::writeToString(doc, o);
            if (treeRes) {
                const std::string expected = JsonWriter::formatJson(treeRes.value(), o);
                const bool same = streamOk && streamed == expected && full && full.value() == expected;
                if (!same && allIdentical) {
                    std::cerr << "[streaming writer mismatch] it=" << it << " combo=" << combo << "\n"
                              << expected << "\n----\n" << streamed << "\n";
                }
                allIdentical = allIdentical && same;
                ++compared;
            } else {
                const bool same = !streamOk && !full && sameStatus(full.status(), treeRes.status());
                if (!same && allIdentical) {
                    std::cerr << "[streaming writer error mismatch] it=" << it << " combo=" << combo << " "
                              << treeRes.status().toString() << "\n";
                }
                allIdentical = allIdentical && same;
                ++failuresCompared;
            }
        }
    }
    CYKIVE_CHECK(ctx, allIdentical);
    CYKIVE_CHECK(ctx, compared > 3000);
    CYKIVE_CHECK(ctx, failuresCompared > 100);

    // Existing showcase type (aliases, polymorphic collider, unordered_map, base64).
    MaterialPreset m;
    m.displayName = "Glass \"clear\"\n";
    m.spectralCurve = {0.25f, std::numeric_limits<float>::infinity()};
    m.thumbnailBytes = {1, 2, 3, 4};
    m.flags["b"] = 2;
    m.flags["a"] = 1;
    m.scalars["x"] = std::numeric_limits<double>::quiet_NaN();
    m.custom = std::string("s");
    TypeRegistry reg2;
    registerPolymorphicJson<JsonPolyBase, JsonPolySphere>(reg2);
    m.collider = std::make_unique<JsonPolySphere>();
    for (int pretty = 0; pretty < 2; ++pretty) {
        JsonWriteOptions o;
        o.pretty = pretty != 0;
        o.typeRegistry = &reg2;
        JsonWriter tree(o);
        auto treeRes = tree.writeStruct(m);
        auto full = JsonWriter::writeToString(m, o);
        CYKIVE_CHECK(ctx, treeRes && full && full.value() == JsonWriter::formatJson(treeRes.value(), o));
    }

    // Buffer-reusing overload.
    std::string buffer = "stale content";
    JsonWriteOptions o;
    o.typeRegistry = &reg;
    const sj::Rich doc = sjRich(r, false, true);
    CYKIVE_CHECK(ctx, JsonWriter::writeToString(doc, buffer, o).isOk());
    auto viaResult = JsonWriter::writeToString(doc, o);
    CYKIVE_CHECK(ctx, viaResult && viaResult.value() == buffer);
}

std::string sjMutate(SjRng& r, std::string text) {
    static const char kChars[] = "{}[]\",:0123456789-+.eEtfnul \\/*\x01\x80\xC3";
    static const char* const kNumbers[] = {"1e400", "-9223372036854775809", "18446744073709551616", "1.5", "-0", "1e-400",
                                           "4e-320", "256", "-1", "65536", "2147483648", "0.0", "1E2", "3", "true"};
    static const char* const kStrings[] = {"\"\\u00e9\"", "\"\\ud83d\\ude00\"", "\"\\ud800\"", "\"NaN\"", "\"Infinity\"",
                                           "\"Red\"", "\"Blue \\\"200\\\"\"", "\"AAEC\"", "\"A===\"", "\"sj.Leaf\"",
                                           "\"cykive.i32\"", "\"cykive.string\"", "null", "{}", "[]", "{\"__some\":1}",
                                           "{\"__float\":\"NaN\"}", "[[1,\"x\"]]", "\"\\/\"", "\"\xF0\x9F\x98\x80\""};
    const size_t count = r.below(4);
    for (size_t m = 0; m < count && !text.empty(); ++m) {
        const size_t pos = r.below(text.size());
        switch (r.below(10)) {
            case 0: text[pos] = kChars[r.below(sizeof(kChars) - 1)]; break;
            case 1: text.insert(pos, 1, kChars[r.below(sizeof(kChars) - 1)]); break;
            case 2: text.erase(pos, 1 + r.below(3)); break;
            case 3: { // duplicate a line (duplicate keys / extra elements in pretty text)
                const size_t b = text.rfind('\n', pos);
                const size_t e = text.find('\n', pos);
                if (b != std::string::npos && e != std::string::npos && e > b) {
                    std::string line = text.substr(b, e - b);
                    if (!line.empty() && line.back() != ',') line.push_back(',');
                    text.insert(b, line);
                }
                break;
            }
            case 4: { // delete a line
                const size_t b = text.rfind('\n', pos);
                const size_t e = text.find('\n', pos);
                if (b != std::string::npos && e != std::string::npos && e > b) text.erase(b, e - b);
                break;
            }
            case 5: { // comment after a structural character
                const size_t p = text.find_first_of(",{[", pos);
                if (p != std::string::npos) text.insert(p + 1, r.chance(50) ? "/* c */" : "// c\n");
                break;
            }
            case 6: { // trailing comma
                const size_t p = text.find_first_of("}]", pos);
                if (p != std::string::npos) text.insert(p, ",");
                break;
            }
            case 7: { // replace a number token
                size_t p = text.find_first_of("-0123456789", pos);
                if (p != std::string::npos) {
                    size_t e = p;
                    while (e < text.size() && std::strchr("-+.eE0123456789", text[e]) != nullptr) ++e;
                    text.replace(p, e - p, kNumbers[r.below(std::size(kNumbers))]);
                }
                break;
            }
            case 8: { // replace a value after ':'
                const size_t p = text.find(':', pos);
                if (p != std::string::npos) {
                    size_t e = p + 1;
                    while (e < text.size() && text[e] == ' ') ++e;
                    if (e < text.size() && text[e] == '"') {
                        size_t q = e + 1;
                        while (q < text.size() && text[q] != '"') q += text[q] == '\\' ? size_t{2} : size_t{1};
                        if (q < text.size()) text.replace(e, q - e + 1, kStrings[r.below(std::size(kStrings))]);
                    } else {
                        text.insert(e, kStrings[r.below(std::size(kStrings))]);
                    }
                }
                break;
            }
            default: { // rename a key to an alias / metadata name
                static const char* const kKeys[] = {"\"label\"", "\"title\"", "\"hitPoints\"", "\"__type\"",
                                                    "\"__version\"", "\"__some\"", "\"value\"", "\"__variantType\"",
                                                    "\"dup\"", "\"cache\"", "\"zzz\""};
                const size_t p = text.find("\":", pos);
                if (p != std::string::npos) {
                    const size_t b = text.rfind('"', p - 1);
                    if (b != std::string::npos && b < p) text.replace(b, p - b + 1, kKeys[r.below(std::size(kKeys))]);
                }
                break;
            }
        }
    }
    return text;
}

JsonReadOptions sjReadOptions(SjRng& r, const TypeRegistry& reg) {
    JsonReadOptions ro;
    ro.typeRegistry = &reg;
    switch (r.below(8)) {
        case 0: ro.allowComments = true; ro.allowTrailingCommas = true; break;
        case 1: ro.limits.maxDepth = static_cast<uint32_t>(2 + r.below(6)); break;
        case 2: ro.limits.maxStringBytes = 3 + r.below(40); break;
        case 3: ro.limits.maxSequenceElements = 1 + r.below(12); break;
        case 4: ro.limits.maxTotalAllocationBytes = 200 + r.below(20000); break;
        case 5: ro.limits.maxStructFields = static_cast<uint32_t>(1 + r.below(12)); break;
        case 6: ro.limits.verifyRootTypeId = false; ro.allowComments = r.chance(50); break;
        default: break;
    }
    return ro;
}

void testPullReaderEquivalence(test::TestContext& ctx, int scale, uint64_t seed) {
    TypeRegistry reg;
    sjRegister(reg);
    SjRng r(0x5EED1234ULL ^ seed);
    size_t accepted = 0, rejected = 0, delegated = 0;
    bool consistent = true;
    for (int it = 0; it < 1500 * scale; ++it) {
        const sj::Rich doc = sjRich(r, false, true);
        JsonWriteOptions wo;
        wo.pretty = r.chance(70);
        wo.indentSpaces = static_cast<int>(r.below(4));
        wo.includeTypeMetadata = r.chance(70);
        wo.typeRegistry = &reg;
        auto js = JsonWriter::writeToString(doc, wo);
        if (!js) {
            consistent = false;
            continue;
        }
        for (int m = 0; m < 6; ++m) {
            const std::string text = m == 0 ? js.value() : sjMutate(r, js.value());
            const JsonReadOptions ro = m == 0 ? JsonReadOptions{} : sjReadOptions(r, reg);
            JsonReadOptions roReg = ro;
            roReg.typeRegistry = &reg;

            sj::Rich viaPull;
            const auto outcome = JsonReader::readFromStringPullOnly(text, viaPull, roReg);
            sj::Rich viaRef;
            Status refSt;
            auto tree = JsonReader::parseJson(text, roReg);
            if (!tree) {
                refSt = tree.status();
            } else {
                JsonReader reader(roReg);
                refSt = reader.readStruct(tree.value(), viaRef);
            }
            sj::Rich viaFull;
            const Status fullSt = JsonReader::readFromString(text, viaFull, roReg);

            bool ok = sameStatus(fullSt, refSt);
            switch (outcome) {
                case JsonReader::PullOutcome::Accepted:
                    ++accepted;
                    ok = ok && refSt.isOk() && sjCanonical(viaPull, reg) == sjCanonical(viaRef, reg);
                    break;
                case JsonReader::PullOutcome::Rejected:
                    ++rejected;
                    ok = ok && !refSt.isOk();
                    break;
                case JsonReader::PullOutcome::Delegated:
                    ++delegated;
                    break;
            }
            if (refSt.isOk()) {
                ok = ok && sjCanonical(viaFull, reg) == sjCanonical(viaRef, reg);
            }
            if (!ok && consistent) {
                std::cerr << "[pull reader mismatch] it=" << it << " m=" << m << " outcome="
                          << static_cast<int>(outcome) << " ref=" << refSt.toString() << " full=" << fullSt.toString()
                          << "\n" << text << "\n";
            }
            consistent = consistent && ok;
        }
    }
    std::cout << "[pull reader] accepted=" << accepted << " rejected=" << rejected << " delegated=" << delegated << "\n";
    CYKIVE_CHECK(ctx, consistent);
    CYKIVE_CHECK(ctx, accepted > 1500);
    CYKIVE_CHECK(ctx, rejected > 1000);
    CYKIVE_CHECK(ctx, delegated > 10);
}

void testPullReaderTargetedCases(test::TestContext& ctx) {
    TypeRegistry reg;
    sjRegister(reg);
    JsonReadOptions ro;
    ro.typeRegistry = &reg;
    const auto compare = [&](std::string_view text, const JsonReadOptions& opts) {
        sj::Rich a;
        sj::Rich b;
        const Status sa = JsonReader::readFromString(text, a, opts);
        Status sb;
        auto tree = JsonReader::parseJson(text, opts);
        if (!tree) {
            sb = tree.status();
        } else {
            JsonReader reader(opts);
            sb = reader.readStruct(tree.value(), b);
        }
        return sameStatus(sa, sb) && (!sb.isOk() || sjCanonical(a, reg) == sjCanonical(b, reg));
    };
    const auto expectSame = [&](std::string_view text, const JsonReadOptions& opts) {
        const bool same = compare(text, opts);
        ctx.check(same, "pull reader == tree reader", __FILE__, __LINE__);
        if (!same) std::cerr << "  for: " << text << "\n";
    };
    // Duplicate keys: last one wins (tree path).
    sj::Rich dupOut;
    const std::string dupText = R"({"i32": 1, "i32": 2, "leaves": [{"a": 1, "a": 5}]})";
    CYKIVE_CHECK(ctx, JsonReader::readFromStringPullOnly(dupText, dupOut, ro) == JsonReader::PullOutcome::Delegated);
    expectSame(dupText, ro);
    CYKIVE_CHECK(ctx, JsonReader::readFromString(dupText, dupOut, ro).isOk() && dupOut.i32 == 2 &&
                          dupOut.leaves.size() == 1 && dupOut.leaves[0].a == 5);
    // Escaped duplicate key ("a" vs "\u0061") is still a duplicate.
    expectSame(R"({"text": "x", "te\u0078t": "y"})", ro);
    // Aliases, transient, defaults, metadata keys in unusual positions.
    expectSame(R"({"Upper": {"__some": 3}, "__version": 4, "alias": {"title": "t", "label": "l"},
                                 "tr": {"cache": 99}, "__type": "sj.Rich"})", ro);
    expectSame(R"({"__type": "sj.Other"})", ro);
    expectSame(R"({"__version": 70000})", ro);
    expectSame(R"({"__version": "4"})", ro);
    expectSame(R"({"f32": {"__float": "-Infinity", "junk": [1, {"a": "}"}]}, "f64": {"__float": 1}})", ro);
    expectSame(R"({"f64": {"__float": "nan"}})", ro);
    expectSame(R"({"ooi": {"__some": null}, "oosome": {"__some": {"__some": 4}}, "oup": {"__some": null}})", ro);
    expectSame(R"({"ooi": {"__some": 1, "x": 2}})", ro);
    expectSame(R"({"bytes": [1, 2, 255], "imap": [[1, "a"], [1, "b"]]})", ro);
    expectSame(R"({"bytes": "AAE=", "umap": [[3, {"a": 1}], [-1, {"tag": "x"}]]})", ro);
    expectSame(R"({"bytes": "AAE"})", ro);
    expectSame(R"({"bytes": [1, 256]})", ro);
    expectSame(R"({"imap": [[1, "a", 3]]})", ro);
    expectSame(R"({"imap": [[1]]})", ro);
    expectSame(R"({"var": {"value": 5, "__variantType": "cykive.i32"}})", ro);
    expectSame(R"({"var": {"__variantType": null}})", ro);
    expectSame(R"({"var": {"__variantType": "nope", "value": 1}})", ro);
    expectSame(R"({"poly": {"s": "z", "__type": "sj.PolyA", "zz": [1]}, "spoly": {"__type": "sj.PolyC", "c": 8}})", ro);
    expectSame(R"({"poly": {"__type": "sj.Unknown"}})", ro);
    expectSame(R"({"color": "Blue \"200\"", "plain": 7, "u8": 255, "i8": -128, "u64": 18446744073709551615})", ro);
    expectSame(R"({"i64": -9223372036854775809})", ro);
    expectSame(R"({"f64": -9223372036854775809, "f32": 1e39})", ro);
    expectSame(R"({"flag": 2, "arr": [1, 2, 3, 4, 5], "nested": [[1.5], []]})", ro);
    expectSame(R"({"flag": 0.5})", ro);
    expectSame(R"({"text": "\ud83d\ude00\u00e9\n\/"})", ro);
    JsonReadOptions jsonc = ro;
    jsonc.allowComments = true;
    jsonc.allowTrailingCommas = true;
    expectSame("// head\n{ /* a */ \"ints\": [1, 2, /* x ] */ 3,], \"smap\": {\"k\": 1, // }\n},}", jsonc);
    expectSame("{\"ints\": [1, 2,]}", ro);
    expectSame("{} /* unterminated", jsonc);
    expectSame("{\"ints\": [1 /", jsonc);
    // Count table (>= 16 elements) and nesting.
    std::string big = "{\"ints\": [";
    for (int i = 0; i < 100; ++i) big += (i != 0 ? "," : "") + std::to_string(i);
    big += "], \"nested\": [[1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17], []]}";
    expectSame(big, ro);
    sj::Rich bigOut;
    CYKIVE_CHECK(ctx, JsonReader::readFromStringPullOnly(big, bigOut, ro) == JsonReader::PullOutcome::Accepted &&
                          bigOut.ints.size() == 100 && bigOut.ints[99] == 99 && bigOut.nested[0].size() == 17);
    // Limits.
    JsonReadOptions lim = ro;
    lim.limits.maxSequenceElements = 3;
    expectSame(R"({"ints": [1, 2, 3]})", lim);
    expectSame(R"({"ints": [1, 2, 3, 4]})", lim);
    expectSame(R"({"smap": {"a": 1, "b": 2, "c": 3, "d": 4}})", lim);
    expectSame(R"({"smap": {"a": 1, "a": 2, "a": 3, "b": 4}})", lim);
    lim = ro;
    lim.limits.maxDepth = 2;
    expectSame(R"({"leaves": [{"a": 1}]})", lim);
    expectSame(R"({"leaves": []})", lim);
    lim = ro;
    lim.limits.maxStringBytes = 4;
    expectSame(R"({"text": "abcd"})", lim);
    expectSame(R"({"text": "abcde"})", lim);
    expectSame(R"({"text": "ab\u00e9"})", lim);
    lim = ro;
    lim.limits.maxTotalAllocationBytes = 300;
    expectSame(R"({"text": "abcd"})", lim);
    expectSame(R"({"ints": [1, 2, 3, 4, 5, 6, 7, 8, 9, 10]})", lim);
    lim = ro;
    lim.limits.maxStructFields = 2;
    expectSame(R"({"__type": "sj.Rich", "__version": 4, "i8": 1, "i32": 2})", lim);
    expectSame(R"({"i8": 1, "i32": 2, "zz": 3})", lim);
    // Invalid documents never touch `out`.
    sj::Rich untouched;
    untouched.i32 = 1234;
    CYKIVE_CHECK(ctx, !JsonReader::readFromString(R"({"i32": 5, "i64": })", untouched, ro).isOk() &&
                          untouched.i32 == 1234);
}

void testPullReaderAliasesAndMigrations(test::TestContext& ctx, int scale, uint64_t seed) {
    TypeRegistry reg;
    registerPolymorphicJson<JsonPolyBase, JsonPolySphere>(reg);
    MigrationRegistry migrations;
    (void)migrations.addMigration<CameraV1, CameraV2>([](const CameraV1& v1, CameraV2& v2) {
        v2.fovRad = static_cast<double>(v1.fovDeg) * 0.017453292519943295;
        v2.nearClip = static_cast<double>(v1.nearClip);
    });
    (void)migrations.addMigration<CameraV2, CameraV3>([](const CameraV2& v2, CameraV3& v3) {
        v3.fovRad = v2.fovRad;
        v3.nearClip = v2.nearClip;
        v3.farClip = v2.farClip;
    });
    (void)migrations.addMigration<CameraV3, CameraV4>([](const CameraV3& v3, CameraV4& v4) {
        v4.fovRad = v3.fovRad;
        v4.nearClip = v3.nearClip;
        v4.farClip = v3.farClip;
        v4.reverseZ = v3.reverseZ;
    });
    migrations.attachJsonDecoder<CameraV1>();
    migrations.attachJsonDecoder<CameraV2>();
    migrations.attachJsonDecoder<CameraV3>();

    SjRng r(0xA11A5ULL ^ seed);
    bool consistent = true;
    size_t accepted = 0;
    const auto canon = [&](const auto& v) {
        JsonWriteOptions o;
        o.pretty = false;
        o.typeRegistry = &reg;
        JsonWriter w(o);
        auto t = w.writeStruct(v);
        return t ? JsonWriter::formatJson(t.value(), o) : std::string("<err>");
    };
    for (int it = 0; it < 600 * scale; ++it) {
        std::string text;
        if (it % 2 == 0) {
            text = "{\"__type\": \"cyngine.Camera\", \"__version\": " + std::to_string(1 + r.below(5)) +
                   ", \"fovDeg\": 45.5, \"nearClip\": 0.5, \"fovRad\": 1.25, \"farClip\": 900, \"reverseZ\": false, "
                   "\"projection\": \"Ortho\"}";
        } else {
            MaterialPreset m;
            m.displayName = sjString(r, false);
            m.ior = sjDouble(r, false);
            m.spectralCurve = {0.5f, 1.5f};
            m.flags["f"] = 1;
            if (r.chance(50)) m.collider = std::make_unique<JsonPolySphere>();
            JsonWriteOptions wo;
            wo.typeRegistry = &reg;
            text = JsonWriter::writeToString(m, wo).value();
            static const char* const kRenames[][2] = {{"\"displayName\"", "\"name\""},
                                                      {"\"displayName\"", "\"mat_name\""},
                                                      {"\"ior\"", "\"refractionIndex\""}};
            const auto& ren = kRenames[r.below(3)];
            const size_t p = text.find(ren[0]);
            if (p != std::string::npos && r.chance(70)) text.replace(p, std::strlen(ren[0]), ren[1]);
        }
        for (int m = 0; m < 4; ++m) {
            const std::string t = m == 0 ? text : sjMutate(r, text);
            JsonReadOptions ro = sjReadOptions(r, reg);
            ro.typeRegistry = &reg;
            if (it % 2 == 0) ro.migrations = &migrations;
            const auto check = [&](auto tag) {
                using T = decltype(tag);
                T a{};
                T b{};
                const auto outcome = JsonReader::readFromStringPullOnly(t, a, ro);
                Status sb;
                auto tree = JsonReader::parseJson(t, ro);
                if (!tree) {
                    sb = tree.status();
                } else {
                    JsonReader reader(ro);
                    sb = reader.readStruct(tree.value(), b);
                }
                T c{};
                const Status sc = JsonReader::readFromString(t, c, ro);
                bool ok = sameStatus(sc, sb);
                if (outcome == JsonReader::PullOutcome::Accepted) {
                    ++accepted;
                    ok = ok && sb.isOk() && canon(a) == canon(b);
                } else if (outcome == JsonReader::PullOutcome::Rejected) {
                    ok = ok && !sb.isOk();
                }
                if (sb.isOk()) ok = ok && canon(c) == canon(b);
                if (!ok && consistent) std::cerr << "[alias/migration mismatch] " << sb.toString() << "\n" << t << "\n";
                consistent = consistent && ok;
            };
            if (it % 2 == 0) {
                check(CameraV4{});
            } else {
                check(MaterialPreset{});
            }
        }
    }
    CYKIVE_CHECK(ctx, consistent);
    CYKIVE_CHECK(ctx, accepted > 400);
}

void testStreamingJsonAllocationBudget(test::TestContext& ctx) {
    sj::WorldLite w;
    w.level = "Level_With_A_Long_Name";
    w.entities.resize(1000);
    for (size_t i = 0; i < w.entities.size(); ++i) {
        auto& e = w.entities[i];
        e.id = static_cast<uint32_t>(i);
        e.name = "Goblin_" + std::to_string(i);
        e.x = static_cast<float>(i) * 0.5f;
        e.y = 1.25f;
        e.health = static_cast<int32_t>(i % 100);
        e.inventory = {1, 2, static_cast<uint32_t>(i)};
    }
    std::string text;
    CYKIVE_CHECK(ctx, JsonWriter::writeToString(w, text).isOk()); // warm-up: buffer + tables
    uint64_t before = g_jsonTestAllocs.load();
    CYKIVE_CHECK(ctx, JsonWriter::writeToString(w, text).isOk());
    const uint64_t writeAllocs = g_jsonTestAllocs.load() - before;
    CYKIVE_CHECK(ctx, !kJsonExactBudgets || writeAllocs <= 2); // reused buffer: no per-entity allocation

    sj::WorldLite r;
    CYKIVE_CHECK(ctx, JsonReader::readFromString(text, r).isOk());
    before = g_jsonTestAllocs.load();
    CYKIVE_CHECK(ctx, JsonReader::readFromString(text, r).isOk());
    const uint64_t readAllocs = g_jsonTestAllocs.load() - before;
    // Target's own storage: one inventory vector per entity (names fit SSO) + a few per document.
    CYKIVE_CHECK(ctx, !kJsonExactBudgets || readAllocs <= w.entities.size() + 16);
    CYKIVE_CHECK(ctx, r.entities.size() == w.entities.size() && r.entities[999].name == "Goblin_999" &&
                          r.entities[999].inventory == w.entities[999].inventory);
    std::cout << "[json allocations] write=" << writeAllocs << " read=" << readAllocs << " (1000 entities)\n";
}

} // namespace

// Optional arguments for long runs: <iteration scale> <seed>.
int main(int argc, char** argv) {
    const int scale = argc > 1 ? std::max(1, std::atoi(argv[1])) : 1;
    const uint64_t seed = argc > 2 ? std::strtoull(argv[2], nullptr, 0) : 0;
    cykive::test::TestContext ctx;
    testStreamingWriterByteIdentity(ctx, scale, seed);
    testPullReaderEquivalence(ctx, scale, seed);
    testPullReaderTargetedCases(ctx);
    testPullReaderAliasesAndMigrations(ctx, scale, seed);
    testStreamingJsonAllocationBudget(ctx);
    testTypedJsonRoundTripAndDeterminism(ctx);
    testAliasesAndJsonc(ctx);
    testJsonMigrationChainV1ToV4(ctx);
    testAuditVariantNumericAndNonFiniteFloats(ctx);
    testJsonIntegerLiteralOverflow(ctx);
    testJsonStructVsMapObjectLimits(ctx);
    testJsonNestedOptionalRoundTrip(ctx);
    testJsonUtf8Validation(ctx);
    testDynamicJsonWireTypeValidation(ctx);
    return ctx.summary("JsonAndConvertRegression");
}
