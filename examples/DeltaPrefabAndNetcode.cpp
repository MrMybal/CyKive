#include "cykive/CyKive.h"

#include <iostream>
#include <string>

struct ActorSnapshot {
    std::string archetype = "Drone";
    int32_t hp = 100;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

namespace cykive {
template <>
struct TypeSchema<ActorSnapshot> {
    static constexpr std::string_view kTypeName = "example.ActorSnapshot";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("archetype", &ActorSnapshot::archetype);
        s.template field<2>("hp", &ActorSnapshot::hp);
        s.template field<3>("x", &ActorSnapshot::x);
        s.template field<4>("y", &ActorSnapshot::y);
        s.template field<5>("z", &ActorSnapshot::z);
    }
};
} // namespace cykive

int main() {
    ActorSnapshot prefab{"Drone", 100, 0.0f, 0.0f, 0.0f};
    ActorSnapshot instance = prefab;
    instance.x = 24.5f;
    instance.hp = 80;

    // Encode minimal delta overrides (Prefab -> Instance).
    auto deltaBytes = cykive::DeltaCodec::encodeDelta(prefab, instance).value();
    auto fullBytes = cykive::BinaryWriter::writeDocument(instance).value();
    std::cout << "Full snapshot: " << fullBytes.size() << " B, Delta overrides: "
              << deltaBytes.size() << " B\n";

    // Apply overrides onto an updated prefab (archetype renamed) -> overrides preserved!
    ActorSnapshot updatedPrefab = prefab;
    updatedPrefab.archetype = "Drone_Mk2";
    ActorSnapshot rebuilt = updatedPrefab;
    (void)cykive::DeltaCodec::applyDeltaBytes(rebuilt, deltaBytes);
    std::cout << "Rebuilt instance: archetype=" << rebuilt.archetype
              << " hp=" << rebuilt.hp << " x=" << rebuilt.x << "\n";

    // Smallest-Three quaternion packing for netcode.
    cykive::BitWriter bw;
    (void)bw.writeUnitQuatSmallestThree(0.0f, 0.70710678f, 0.0f, 0.70710678f, 10);
    cykive::BitReader br(bw.buffer());
    float qx = 0, qy = 0, qz = 0, qw = 1;
    (void)br.readUnitQuatSmallestThree(qx, qy, qz, qw, 10);
    std::cout << "Smallest-Three quat (" << bw.byteLength() << " B): ("
              << qx << ", " << qy << ", " << qz << ", " << qw << ")\n";
    return 0;
}
