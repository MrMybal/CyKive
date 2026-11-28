#include "cykive/CyKive.h"
#include "TestHarness.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <variant>
#include <vector>

namespace {

using namespace cykive;

enum class BlendMode : uint8_t {
    Opaque = 0,
    AlphaBlend = 1,
    Additive = 2
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Material {
    std::string name = "Default";
    float roughness = 0.5f;
    float metallic = 0.0f;
    bool doubleSided = false;
    BlendMode blend = BlendMode::Opaque;
    Vec3 baseColor{1.0f, 1.0f, 1.0f};
    std::vector<float> weights;
    std::array<uint16_t, 4> lods{0, 1, 2, 3};
    std::optional<std::string> shaderPath;
    std::variant<int32_t, float, std::string> customParam = 0;
    std::map<std::string, float> scalarParams;
    std::unordered_map<std::string, int32_t> intTags;
};

struct ShapeBase {
    virtual ~ShapeBase() = default;
    [[nodiscard]] virtual TypeId cykiveTypeId() const noexcept = 0;
    [[nodiscard]] virtual double area() const noexcept = 0;
};

struct CircleShape : ShapeBase {
    double radius = 1.0;
    [[nodiscard]] TypeId cykiveTypeId() const noexcept override {
        return typeIdFromName("test.CircleShape");
    }
    [[nodiscard]] double area() const noexcept override {
        return 3.14159265358979323846 * radius * radius;
    }
};

struct BoxShape : ShapeBase {
    double width = 2.0;
    double height = 3.0;
    [[nodiscard]] TypeId cykiveTypeId() const noexcept override {
        return typeIdFromName("test.BoxShape");
    }
    [[nodiscard]] double area() const noexcept override {
        return width * height;
    }
};

struct PlainVirtualBase {
    virtual ~PlainVirtualBase() = default;
    int32_t baseTag = 7;
};

struct PlainDerivedA : PlainVirtualBase {
    std::string label = "alpha";
};

} // namespace

namespace cykive {

template <>
struct EnumSchema<BlendMode> {
    static constexpr std::string_view kTypeName = "test.BlendMode";
    static std::vector<EnumEntry> entries() {
        return {
            {"Opaque", 0},
            {"AlphaBlend", 1},
            {"Additive", 2}
        };
    }
};

template <>
struct TypeSchema<Vec3> {
    static constexpr std::string_view kTypeName = "test.Vec3";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("x", &Vec3::x).defaultValue(0.0f);
        s.template field<2>("y", &Vec3::y).defaultValue(0.0f);
        s.template field<3>("z", &Vec3::z).defaultValue(0.0f);
    }
};

template <>
struct TypeSchema<Material> {
    static constexpr std::string_view kTypeName = "test.Material";
    static constexpr SchemaVersion kVersion = 2;

    static void describe(auto& s) {
        s.template field<1>("name", &Material::name)
            .defaultValue(std::string("Default"))
            .alias("matName")
            .category("General")
            .tooltip("Display name of the material");
        s.template field<2>("roughness", &Material::roughness)
            .defaultValue(0.5f)
            .range(0.0, 1.0, 0.01)
            .category("Surface")
            .flags(FieldFlags::DeltaTrack);
        s.template field<3>("metallic", &Material::metallic)
            .defaultValue(0.0f)
            .range(0.0, 1.0, 0.01)
            .category("Surface");
        s.template field<4>("doubleSided", &Material::doubleSided)
            .defaultValue(false)
            .alias("twoSided");
        s.template field<5>("blend", &Material::blend)
            .defaultValue(BlendMode::Opaque);
        s.template field<6>("baseColor", &Material::baseColor)
            .flags(FieldFlags::Color);
        s.template field<7>("weights", &Material::weights);
        s.template field<8>("lods", &Material::lods);
        s.template field<9>("shaderPath", &Material::shaderPath)
            .flags(FieldFlags::AssetRef);
        s.template field<10>("customParam", &Material::customParam);
        s.template field<11>("scalarParams", &Material::scalarParams);
        s.template field<12>("intTags", &Material::intTags);
    }
};

template <>
struct TypeSchema<CircleShape> {
    static constexpr std::string_view kTypeName = "test.CircleShape";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("radius", &CircleShape::radius).defaultValue(1.0).range(0.0, 1000.0);
    }
};

template <>
struct TypeSchema<BoxShape> {
    static constexpr std::string_view kTypeName = "test.BoxShape";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("width", &BoxShape::width).defaultValue(2.0);
        s.template field<2>("height", &BoxShape::height).defaultValue(3.0);
    }
};

template <>
struct TypeSchema<PlainDerivedA> {
    static constexpr std::string_view kTypeName = "test.PlainDerivedA";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("baseTag", &PlainDerivedA::baseTag).defaultValue(7);
        s.template field<2>("label", &PlainDerivedA::label).defaultValue(std::string("alpha"));
    }
};

} // namespace cykive

namespace {

void testDynamicInspectorAccess(test::TestContext& ctx) {
    TypeRegistry reg;
    const TypeInfo& vecInfo = reg.registerType<Vec3>();
    const TypeInfo& matInfo = reg.registerType<Material>();

    CYKIVE_CHECK_EQ(ctx, vecInfo.typeName, std::string("test.Vec3"));
    CYKIVE_CHECK_EQ(ctx, vecInfo.fields.size(), size_t(3));
    CYKIVE_CHECK_EQ(ctx, matInfo.typeName, std::string("test.Material"));
    CYKIVE_CHECK_EQ(ctx, matInfo.version, SchemaVersion(2));
    CYKIVE_CHECK_EQ(ctx, matInfo.fields.size(), size_t(12));

    // Lookups by name and ID.
    CYKIVE_CHECK(ctx, reg.findByName("test.Material") == &matInfo);
    CYKIVE_CHECK(ctx, reg.findById(typeIdOf<Material>()) == &matInfo);

    // Check metadata richness for CyUI / CyGameSDK inspectors.
    const RuntimeFieldInfo* roughField = matInfo.findFieldByName("roughness");
    CYKIVE_CHECK(ctx, roughField != nullptr);
    if (roughField != nullptr) {
        CYKIVE_CHECK_EQ(ctx, roughField->meta.id, FieldId(2));
        CYKIVE_CHECK(ctx, roughField->meta.range.hasRange);
        CYKIVE_CHECK_EQ(ctx, roughField->meta.range.minValue, 0.0);
        CYKIVE_CHECK_EQ(ctx, roughField->meta.range.maxValue, 1.0);
        CYKIVE_CHECK_EQ(ctx, roughField->meta.category, std::string("Surface"));
        CYKIVE_CHECK(ctx, hasFlag(roughField->meta.flags, FieldFlags::DeltaTrack));
        CYKIVE_CHECK(ctx, roughField->meta.hasDefault);
    }

    // Create opaque instance without knowing C++ type at call site.
    std::shared_ptr<void> opaque = matInfo.createShared();
    CYKIVE_CHECK(ctx, opaque != nullptr);

    // Read & write via canonical name, alias, and FieldId.
    CYKIVE_CHECK(ctx, TypeRegistry::setField(matInfo, opaque.get(), "matName", DynamicValue("Gold")).isOk());
    CYKIVE_CHECK(ctx, TypeRegistry::setField(matInfo, opaque.get(), "roughness", DynamicValue(0.25)).isOk());
    CYKIVE_CHECK(ctx, TypeRegistry::setField(matInfo, opaque.get(), "twoSided", DynamicValue(true)).isOk());
    CYKIVE_CHECK(ctx, TypeRegistry::setFieldById(matInfo, opaque.get(), 5, DynamicValue(int64_t(2))).isOk());

    auto nameRes = TypeRegistry::getField(matInfo, opaque.get(), "name");
    CYKIVE_CHECK(ctx, nameRes.isOk());
    CYKIVE_CHECK_EQ(ctx, nameRes.value().asString().value(), std::string("Gold"));

    auto roughRes = TypeRegistry::getFieldById(matInfo, opaque.get(), 2);
    CYKIVE_CHECK(ctx, roughRes.isOk());
    CYKIVE_CHECK(ctx, std::abs(roughRes.value().asDouble().value() - 0.25) < 1e-6);

    auto dsRes = TypeRegistry::getField(matInfo, opaque.get(), "doubleSided");
    CYKIVE_CHECK(ctx, dsRes.isOk());
    CYKIVE_CHECK_EQ(ctx, dsRes.value().asBool().value(), true);

    // Inspect nested struct pointer dynamically via TypeRegistry.
    const RuntimeFieldInfo* colorField = matInfo.findFieldByName("baseColor");
    CYKIVE_CHECK(ctx, colorField != nullptr);
    if (colorField != nullptr) {
        const TypeInfo* colorType = reg.findById(colorField->meta.fieldTypeId);
        CYKIVE_CHECK(ctx, colorType == &vecInfo);
        void* colorPtr = colorField->mutablePtr(opaque.get());
        CYKIVE_CHECK(ctx, TypeRegistry::setField(*colorType, colorPtr, "x", DynamicValue(0.8)).isOk());
        auto* typedMat = static_cast<Material*>(opaque.get());
        CYKIVE_CHECK(ctx, std::abs(typedMat->baseColor.x - 0.8f) < 1e-6f);
        CYKIVE_CHECK_EQ(ctx, typedMat->blend, BlendMode::Additive);
    }
}

void testStlAdaptersAndDeterminism(test::TestContext& ctx) {
    static_assert(wireTypeOf<std::vector<float>>() == WireType::BulkPodArray);
    static_assert(wireTypeOf<std::array<uint16_t, 4>>() == WireType::BulkPodArray);
    static_assert(wireTypeOf<std::span<double>>() == WireType::BulkPodArray);
    static_assert(wireTypeOf<std::vector<Vec3>>() == WireType::Sequence);
    static_assert(wireTypeOf<std::optional<int32_t>>() == WireType::Optional);
    static_assert(wireTypeOf<std::variant<int32_t, float>>() == WireType::Variant);
    static_assert(wireTypeOf<std::map<std::string, int32_t>>() == WireType::Map);
    static_assert(wireTypeOf<std::unordered_map<std::string, int32_t>>() == WireType::Map);
    static_assert(wireTypeOf<std::unique_ptr<ShapeBase>>() == WireType::Variant);
    static_assert(wireTypeOf<std::shared_ptr<ShapeBase>>() == WireType::Variant);

    std::unordered_map<std::string, int32_t> unordered;
    unordered["zeta"] = 3;
    unordered["alpha"] = 1;
    unordered["mid"] = 2;

    const auto sorted = sortedMapEntries(unordered);
    CYKIVE_CHECK_EQ(ctx, sorted.size(), size_t(3));
    CYKIVE_CHECK_EQ(ctx, sorted[0]->first, std::string("alpha"));
    CYKIVE_CHECK_EQ(ctx, sorted[1]->first, std::string("mid"));
    CYKIVE_CHECK_EQ(ctx, sorted[2]->first, std::string("zeta"));
}

void testPolymorphicRegistry(test::TestContext& ctx) {
    TypeRegistry reg;
    const TypeId shapeBaseId = typeIdFromName("test.ShapeBase");
    reg.registerDerived<ShapeBase, CircleShape>("test.ShapeBase");
    reg.registerDerived<ShapeBase, BoxShape>("test.ShapeBase");

    auto circle = reg.createUniqueDerived<ShapeBase>(typeIdOf<CircleShape>(), shapeBaseId);
    auto box = reg.createSharedDerived<ShapeBase>(typeIdOf<BoxShape>(), shapeBaseId);
    CYKIVE_CHECK(ctx, circle != nullptr);
    CYKIVE_CHECK(ctx, box != nullptr);

    const PolymorphicBinding* detectedCircle = reg.detectDerivedBinding(shapeBaseId, circle.get());
    const PolymorphicBinding* detectedBox = reg.detectDerivedBinding(shapeBaseId, box.get());
    CYKIVE_CHECK(ctx, detectedCircle != nullptr);
    CYKIVE_CHECK(ctx, detectedBox != nullptr);
    if (detectedCircle != nullptr && detectedBox != nullptr) {
        CYKIVE_CHECK_EQ(ctx, detectedCircle->derivedTypeId, typeIdOf<CircleShape>());
        CYKIVE_CHECK_EQ(ctx, detectedBox->derivedTypeId, typeIdOf<BoxShape>());

        // Modify derived field dynamically through opaque Base*.
        const TypeInfo* circleInfo = reg.findById(detectedCircle->derivedTypeId);
        void* derivedPtr = detectedCircle->toDerivedMutable(circle.get());
        CYKIVE_CHECK(ctx, TypeRegistry::setField(*circleInfo, derivedPtr, "radius", DynamicValue(5.0)).isOk());
        CYKIVE_CHECK(ctx, std::abs(circle->area() - (3.14159265358979323846 * 25.0)) < 1e-9);
    }

    // Also test plain virtual base without cykiveTypeId() (via dynamic_cast probe, no typeid().name()).
    const TypeId plainBaseId = typeIdFromName("test.PlainVirtualBase");
    reg.registerDerived<PlainVirtualBase, PlainDerivedA>("test.PlainVirtualBase");
    auto plainObj = reg.createUniqueDerived<PlainVirtualBase>(typeIdOf<PlainDerivedA>(), plainBaseId);
    CYKIVE_CHECK(ctx, plainObj != nullptr);
    const PolymorphicBinding* plainBinding = reg.detectDerivedBinding(plainBaseId, plainObj.get());
    CYKIVE_CHECK(ctx, plainBinding != nullptr);
    if (plainBinding != nullptr) {
        CYKIVE_CHECK_EQ(ctx, plainBinding->derivedTypeId, typeIdOf<PlainDerivedA>());
    }
}

} // namespace

// ---------------------------------------------------------------------------------------------
// Audit regressions: shared kTypeName across C++ types, polymorphic binding publication,
// range-checked TypeRegistry::setField.
// ---------------------------------------------------------------------------------------------
namespace {

// Two historical versions of one schema type: same kTypeName, different layouts.
struct RegressPlayerV1 {
    std::string name;
    int32_t hp = 0;
};

struct RegressPlayer {
    int32_t hp = 0;
    std::string name;
    float speed = 0.0f;
};

enum class RegressColor : uint8_t {
    Red = 0,
    Green = 1
};

enum class RegressSignedEnum : int8_t {
    Low = -100,
    High = 100
};

struct RegressNarrowFields {
    int8_t i8 = 0;
    int64_t i64 = 0;
    uint8_t u8 = 0;
    uint64_t u64 = 0;
    float f32 = 0.0f;
    double f64 = 0.0;
    bool flag = false;
    RegressColor color = RegressColor::Red;
    RegressSignedEnum signedEnum = RegressSignedEnum::Low;
};

} // namespace

namespace cykive {

template <>
struct TypeSchema<RegressPlayerV1> {
    static constexpr std::string_view kTypeName = "regress.Player";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("name", &RegressPlayerV1::name);
        s.template field<2>("hp", &RegressPlayerV1::hp);
    }
};

template <>
struct TypeSchema<RegressPlayer> {
    static constexpr std::string_view kTypeName = "regress.Player";
    static constexpr SchemaVersion kVersion = 2;
    static void describe(auto& s) {
        s.template field<2>("hp", &RegressPlayer::hp);
        s.template field<1>("name", &RegressPlayer::name);
        s.template field<3>("speed", &RegressPlayer::speed);
    }
};

template <>
struct TypeSchema<RegressNarrowFields> {
    static constexpr std::string_view kTypeName = "regress.NarrowFields";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("i8", &RegressNarrowFields::i8);
        s.template field<2>("i64", &RegressNarrowFields::i64);
        s.template field<3>("u8", &RegressNarrowFields::u8);
        s.template field<4>("u64", &RegressNarrowFields::u64);
        s.template field<5>("f32", &RegressNarrowFields::f32);
        s.template field<6>("f64", &RegressNarrowFields::f64);
        s.template field<7>("flag", &RegressNarrowFields::flag);
        s.template field<8>("color", &RegressNarrowFields::color);
        s.template field<9>("signedEnum", &RegressNarrowFields::signedEnum);
    }
};

} // namespace cykive

namespace {

void testSharedTypeNameRegistration(test::TestContext& ctx) {
    const TypeId playerId = typeIdOf<RegressPlayer>();
    CYKIVE_CHECK_EQ(ctx, playerId, typeIdOf<RegressPlayerV1>());

    // Old version first, then current version (the documented historical-schema setup).
    TypeRegistry reg;
    const TypeInfo& v1Info = reg.registerType<RegressPlayerV1>();
    const TypeInfo& v2Info = reg.registerType<RegressPlayer>();
    CYKIVE_CHECK(ctx, &v1Info != &v2Info);
    CYKIVE_CHECK_EQ(ctx, v1Info.version, 1u);
    CYKIVE_CHECK_EQ(ctx, v2Info.version, 2u);
    CYKIVE_CHECK_EQ(ctx, v1Info.sizeBytes, sizeof(RegressPlayerV1));
    CYKIVE_CHECK_EQ(ctx, v2Info.sizeBytes, sizeof(RegressPlayer));
    CYKIVE_CHECK_EQ(ctx, v2Info.fields.size(), size_t{3});
    CYKIVE_CHECK(ctx, &reg.registerType<RegressPlayer>() == &v2Info);
    CYKIVE_CHECK(ctx, &reg.registerType<RegressPlayerV1>() == &v1Info);
    CYKIVE_CHECK(ctx, reg.findType<RegressPlayer>() == &v2Info);
    CYKIVE_CHECK(ctx, reg.findType<RegressPlayerV1>() == &v1Info);
    // TypeId / name lookups resolve to the highest version.
    CYKIVE_CHECK(ctx, reg.findById(playerId) == &v2Info);
    CYKIVE_CHECK(ctx, reg.findByName("regress.Player") == &v2Info);
    CYKIVE_CHECK_EQ(ctx, reg.findAllById(playerId).size(), size_t{2});
    CYKIVE_CHECK_EQ(ctx, reg.allTypes().size(), size_t{1});

    // setField through each TypeInfo touches only its own C++ layout.
    RegressPlayer p;
    CYKIVE_CHECK(ctx, TypeRegistry::setField(v2Info, &p, "speed", DynamicValue(1.5)).isOk());
    CYKIVE_CHECK(ctx, TypeRegistry::setField(v2Info, &p, "hp", DynamicValue(int64_t{42})).isOk());
    CYKIVE_CHECK(ctx, TypeRegistry::setField(v2Info, &p, "name", DynamicValue("hero")).isOk());
    CYKIVE_CHECK_EQ(ctx, p.hp, 42);
    CYKIVE_CHECK(ctx, p.name == "hero");
    CYKIVE_CHECK(ctx, p.speed == 1.5f);

    RegressPlayerV1 old;
    CYKIVE_CHECK(ctx, TypeRegistry::setField(v1Info, &old, "hp", DynamicValue(int64_t{7})).isOk());
    CYKIVE_CHECK(ctx, TypeRegistry::setField(v1Info, &old, "name", DynamicValue("legacy")).isOk());
    CYKIVE_CHECK_EQ(ctx, old.hp, 7);
    CYKIVE_CHECK(ctx, old.name == "legacy");
    CYKIVE_CHECK(ctx, TypeRegistry::setField(v1Info, &old, "speed", DynamicValue(1.0)).code == ErrorCode::UnknownType);

    // Reverse registration order: findById still prefers the highest version.
    TypeRegistry reg2;
    const TypeInfo& r2v2 = reg2.registerType<RegressPlayer>();
    const TypeInfo& r2v1 = reg2.registerType<RegressPlayerV1>();
    CYKIVE_CHECK_EQ(ctx, r2v1.version, 1u);
    CYKIVE_CHECK_EQ(ctx, r2v1.sizeBytes, sizeof(RegressPlayerV1));
    CYKIVE_CHECK(ctx, reg2.findById(playerId) == &r2v2);
}

void testPolymorphicBindingPublication(test::TestContext& ctx) {
    TypeRegistry reg;
    const TypeId baseId = typeIdFromName("test.ShapeBase");
    registerPolymorphicJson<ShapeBase, CircleShape>(reg, "test.ShapeBase");

    const PolymorphicBinding* first = reg.findBinding(baseId, typeIdOf<CircleShape>());
    CYKIVE_CHECK(ctx, first != nullptr && static_cast<bool>(first->jsonWrite));
    if (first == nullptr) {
        return;
    }

    // Attaching a codec publishes a new immutable binding; the old pointer stays valid & unchanged.
    reg.setPolymorphicBinaryCodec(
        baseId,
        typeIdOf<CircleShape>(),
        [](BinaryWriter&, const void*) -> Status { return Status::error(ErrorCode::InternalError, "marker"); },
        nullptr);
    const PolymorphicBinding* second = reg.findBinding(baseId, typeIdOf<CircleShape>());
    CYKIVE_CHECK(ctx, second != nullptr && second != first);
    CYKIVE_CHECK(ctx, !first->binaryWrite);
    CYKIVE_CHECK(ctx, static_cast<bool>(first->jsonWrite));
    if (second != nullptr) {
        CYKIVE_CHECK(ctx, static_cast<bool>(second->binaryWrite));
        CYKIVE_CHECK(ctx, static_cast<bool>(second->jsonWrite));
    }
    CYKIVE_CHECK_EQ(ctx, reg.derivedBindingsOf(baseId).size(), size_t{1});
    CYKIVE_CHECK(ctx, second != nullptr && second->derivedTypeInfo == reg.findType<CircleShape>());

    // Concurrent readers invoke binding callbacks outside the registry lock while another thread
    // keeps re-registering the same pair (previously: std::function reassigned under the reader).
    std::atomic<bool> stop{false};
    std::atomic<int> failures{0};
    std::vector<std::thread> readers;
    for (int t = 0; t < 3; ++t) {
        readers.emplace_back([&]() {
            auto circle = std::make_unique<CircleShape>();
            circle->radius = 2.0;
            int iterations = 0;
            while (!stop.load(std::memory_order_acquire) || iterations < 200) {
                ++iterations;
                const PolymorphicBinding* b = reg.detectDerivedBinding(baseId, circle.get());
                if (b == nullptr || !b->jsonWrite) {
                    failures.fetch_add(1);
                    continue;
                }
                JsonWriter writer;
                if (!b->jsonWrite(writer, circle.get()).isOk()) {
                    failures.fetch_add(1);
                }
                if (iterations > 100000) {
                    break;
                }
            }
        });
    }
    for (int i = 0; i < 300; ++i) {
        registerPolymorphicJson<ShapeBase, CircleShape>(reg, "test.ShapeBase");
        registerPolymorphicBinary<ShapeBase, CircleShape>(reg, "test.ShapeBase");
    }
    stop.store(true, std::memory_order_release);
    for (auto& th : readers) {
        th.join();
    }
    CYKIVE_CHECK_EQ(ctx, failures.load(), 0);
    CYKIVE_CHECK_EQ(ctx, reg.derivedBindingsOf(baseId).size(), size_t{1});
}

void testCheckedSetFieldNarrowing(test::TestContext& ctx) {
    TypeRegistry reg;
    const TypeInfo& info = reg.registerType<RegressNarrowFields>();
    RegressNarrowFields s;

    // int8: 300 used to be stored as 44 with an OK status.
    Status st = TypeRegistry::setField(info, &s, "i8", DynamicValue(int64_t{300}));
    CYKIVE_CHECK(ctx, st.code == ErrorCode::TypeMismatch);
    CYKIVE_CHECK_EQ(ctx, s.i8, int8_t{0});
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "i8", DynamicValue(int64_t{-129})).code == ErrorCode::TypeMismatch);
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "i8", DynamicValue(uint64_t{200})).code == ErrorCode::TypeMismatch);
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "i8", DynamicValue(int64_t{-128})).isOk());
    CYKIVE_CHECK_EQ(ctx, s.i8, int8_t{-128});
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "i8", DynamicValue(uint64_t{127})).isOk());
    CYKIVE_CHECK_EQ(ctx, s.i8, int8_t{127});

    // int64 from a uint64 above INT64_MAX used to wrap negative.
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "i64", DynamicValue(uint64_t{0x8000000000000000ULL})).code ==
                          ErrorCode::TypeMismatch);
    CYKIVE_CHECK_EQ(ctx, s.i64, int64_t{0});

    // Unsigned: negative and out-of-range values rejected.
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "u8", DynamicValue(int64_t{-1})).code == ErrorCode::TypeMismatch);
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "u8", DynamicValue(uint64_t{256})).code == ErrorCode::TypeMismatch);
    CYKIVE_CHECK_EQ(ctx, s.u8, uint8_t{0});
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "u8", DynamicValue(int64_t{255})).isOk());
    CYKIVE_CHECK_EQ(ctx, s.u8, uint8_t{255});
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "u64", DynamicValue(int64_t{-5})).code == ErrorCode::TypeMismatch);
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "u64", DynamicValue(uint64_t{0xFFFFFFFFFFFFFFFFULL})).isOk());
    CYKIVE_CHECK_EQ(ctx, s.u64, uint64_t{0xFFFFFFFFFFFFFFFFULL});

    // double -> float out of range was UB.
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "f32", DynamicValue(1e300)).code == ErrorCode::TypeMismatch);
    CYKIVE_CHECK(ctx, s.f32 == 0.0f);
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "f32", DynamicValue(-0.25)).isOk());
    CYKIVE_CHECK(ctx, s.f32 == -0.25f);
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "f32", DynamicValue(std::numeric_limits<double>::infinity())).isOk());
    CYKIVE_CHECK(ctx, std::isinf(s.f32));
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "f64", DynamicValue(1e300)).isOk());
    CYKIVE_CHECK(ctx, s.f64 == 1e300);

    // bool stays strict.
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "flag", DynamicValue(int64_t{1})).code == ErrorCode::TypeMismatch);
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "flag", DynamicValue(true)).isOk());
    CYKIVE_CHECK(ctx, s.flag);

    // Enums are range-checked against their underlying type.
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "color", DynamicValue(int64_t{300})).code == ErrorCode::TypeMismatch);
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "color", DynamicValue(int64_t{-1})).code == ErrorCode::TypeMismatch);
    CYKIVE_CHECK(ctx, s.color == RegressColor::Red);
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "color", DynamicValue(int64_t{1})).isOk());
    CYKIVE_CHECK(ctx, s.color == RegressColor::Green);
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "signedEnum", DynamicValue(int64_t{-200})).code == ErrorCode::TypeMismatch);
    CYKIVE_CHECK(ctx, TypeRegistry::setField(info, &s, "signedEnum", DynamicValue(int64_t{100})).isOk());
    CYKIVE_CHECK(ctx, s.signedEnum == RegressSignedEnum::High);

    auto colorRes = TypeRegistry::getField(info, &s, "color");
    CYKIVE_CHECK(ctx, colorRes.isOk() && colorRes.value() == DynamicValue(int64_t{1}));
}

} // namespace

int main() {
    cykive::test::TestContext ctx;
    testDynamicInspectorAccess(ctx);
    testStlAdaptersAndDeterminism(ctx);
    testPolymorphicRegistry(ctx);
    testSharedTypeNameRegistration(ctx);
    testPolymorphicBindingPublication(ctx);
    testCheckedSetFieldNarrowing(ctx);
    return ctx.summary("ReflectionRegression");
}
