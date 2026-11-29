#include "cykive/CyKive.h"
#include "TestHarness.h"

#include <cmath>
#include <cstdint>
#include <iostream>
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

int main() {
    cykive::test::TestContext ctx;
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
