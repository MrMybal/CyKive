#include "cykive/CyKive.h"

#include <iostream>
#include <string>

struct SettingsV1 {
    int32_t width = 1280;
    int32_t height = 720;
};

struct SettingsV2 {
    int32_t width = 1920;
    int32_t height = 1080;
    float renderScale = 1.0f;
    std::string qualityPreset = "High";
};

namespace cykive {
template <>
struct TypeSchema<SettingsV1> {
    static constexpr std::string_view kTypeName = "example.VideoSettings";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("width", &SettingsV1::width);
        s.template field<2>("height", &SettingsV1::height);
    }
};

template <>
struct TypeSchema<SettingsV2> {
    static constexpr std::string_view kTypeName = "example.VideoSettings";
    static constexpr SchemaVersion kVersion = 2;
    static void describe(auto& s) {
        s.template field<1>("width", &SettingsV2::width);
        s.template field<2>("height", &SettingsV2::height);
        s.template field<3>("renderScale", &SettingsV2::renderScale).defaultValue(1.0f);
        s.template field<4>("qualityPreset", &SettingsV2::qualityPreset)
            .defaultValue(std::string("High"));
    }
};
} // namespace cykive

int main() {
    cykive::MigrationRegistry migrations;
    (void)migrations.addMigration<SettingsV1, SettingsV2>(
        [](const SettingsV1& v1, SettingsV2& v2) {
            v2.width = v1.width;
            v2.height = v1.height;
            v2.renderScale = (v1.width >= 1920) ? 1.0f : 0.75f;
            v2.qualityPreset = (v1.width >= 1920) ? "Ultra" : "Medium";
        });

    if (!migrations.validate()) {
        std::cerr << "Invalid migration graph\n";
        return 1;
    }

    SettingsV1 oldSettings{1280, 720};
    auto oldBytes = cykive::BinaryWriter::writeDocument(oldSettings).value();

    cykive::ReadOptions opts;
    opts.migrations = &migrations;
    auto migrated = cykive::BinaryReader::readDocument<SettingsV2>(oldBytes, opts).value();

    std::cout << "Migrated v1 -> v2: " << migrated.width << "x" << migrated.height
              << " scale=" << migrated.renderScale
              << " preset=" << migrated.qualityPreset << "\n";
    return 0;
}
