#include "cykive/CyKive.h"
#include "TestHarness.h"

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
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

int main() {
    cykive::test::TestContext ctx;
    testDynamicInspectorAccess(ctx);
    testStlAdaptersAndDeterminism(ctx);
    testPolymorphicRegistry(ctx);
    return ctx.summary("ReflectionRegression");
}
