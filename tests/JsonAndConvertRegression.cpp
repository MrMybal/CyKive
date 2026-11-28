#include "cykive/CyKive.h"
#include "TestHarness.h"

#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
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

int main() {
    cykive::test::TestContext ctx;
    testTypedJsonRoundTripAndDeterminism(ctx);
    testAliasesAndJsonc(ctx);
    testJsonMigrationChainV1ToV4(ctx);
    testAuditVariantNumericAndNonFiniteFloats(ctx);
    return ctx.summary("JsonAndConvertRegression");
}
