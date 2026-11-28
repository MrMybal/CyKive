#include "cykive/CyKive.h"

#include <iostream>
#include <string>
#include <vector>

struct PlayerSave {
    std::string name;
    uint32_t level = 1;
    double playtimeSeconds = 0.0;
    std::vector<float> checkpointPos;
};

namespace cykive {
template <>
struct TypeSchema<PlayerSave> {
    static constexpr std::string_view kTypeName = "example.PlayerSave";
    static constexpr SchemaVersion kVersion = 1;

    static void describe(auto& s) {
        s.template field<1>("name", &PlayerSave::name).defaultValue(std::string("Player"));
        s.template field<2>("level", &PlayerSave::level).defaultValue(uint32_t(1));
        s.template field<3>("playtimeSeconds", &PlayerSave::playtimeSeconds);
        s.template field<4>("checkpointPos", &PlayerSave::checkpointPos);
    }
};
} // namespace cykive

int main() {
    PlayerSave save{"Aria", 27, 45210.5, {12.0f, 3.5f, -48.25f}};

    // 1. Serialize to compact deterministic binary (.cykive) with XXH64 checksum.
    auto binRes = cykive::BinaryWriter::writeDocument(save);
    if (!binRes) {
        std::cerr << binRes.status().toString() << "\n";
        return 1;
    }

    // 2. Deserialize back from binary.
    auto loadedRes = cykive::BinaryReader::readDocument<PlayerSave>(binRes.value());
    if (!loadedRes) {
        std::cerr << loadedRes.status().toString() << "\n";
        return 1;
    }

    // 3. Convert to clean Git-friendly JSON.
    auto jsonRes = cykive::convertBinaryToJson<PlayerSave>(binRes.value());
    if (!jsonRes) {
        std::cerr << jsonRes.status().toString() << "\n";
        return 1;
    }

    std::cout << "Binary size: " << binRes.value().size() << " bytes\n";
    std::cout << "Loaded player: " << loadedRes.value().name
              << " (Lv." << loadedRes.value().level << ")\n";
    std::cout << "JSON:\n" << jsonRes.value();
    return 0;
}
