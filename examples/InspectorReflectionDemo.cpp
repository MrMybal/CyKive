#include "cykive/CyKive.h"

#include <iostream>
#include <string>

struct LightInspectorComponent {
    std::string label = "SunLight";
    float intensity = 3.14f;
    bool castShadows = true;
};

namespace cykive {
template <>
struct TypeSchema<LightInspectorComponent> {
    static constexpr std::string_view kTypeName = "example.LightComponent";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("label", &LightInspectorComponent::label)
            .category("General")
            .tooltip("Display label in CyGameSDK hierarchy");
        s.template field<2>("intensity", &LightInspectorComponent::intensity)
            .range(0.0, 100.0, 0.1)
            .category("Lighting");
        s.template field<3>("castShadows", &LightInspectorComponent::castShadows)
            .category("Shadows");
    }
};
} // namespace cykive

int main() {
    cykive::TypeRegistry registry;
    const auto& info = registry.registerType<LightInspectorComponent>();

    LightInspectorComponent comp;
    void* opaquePtr = &comp;

    // Simulate a generic CyUI / CyMCPSDK inspector iterating fields at runtime.
    std::cout << "Inspecting " << info.typeName << ":\n";
    for (const auto& field : info.fields) {
        auto val = field.getDynamic(opaquePtr);
        std::cout << "  [" << field.meta.category << "] " << field.meta.name
                  << " (id=" << field.meta.id << ", kind=" << cykive::valueKindName(field.meta.valueKind)
                  << ")";
        if (field.meta.range.hasRange) {
            std::cout << " range=[" << field.meta.range.minValue << ", " << field.meta.range.maxValue << "]";
        }
        if (val) {
            if (val.value().isString()) std::cout << " = \"" << val.value().asString().value() << "\"";
            else if (val.value().isDouble()) std::cout << " = " << val.value().asDouble().value();
            else if (val.value().isBool()) std::cout << " = " << (val.value().asBool().value() ? "true" : "false");
        }
        std::cout << "\n";
    }

    (void)cykive::TypeRegistry::setField(info, opaquePtr, "intensity", cykive::DynamicValue(12.5));
    std::cout << "Updated intensity via TypeRegistry: " << comp.intensity << "\n";
    return 0;
}
