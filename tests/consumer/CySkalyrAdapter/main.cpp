// Consumer of the installed CyKive::CySkalyr adapter: the canonical schemas are found through
// the package and produce the frozen bytes of tests/CySkalyrAdaptersRegression.cpp.
#include <cykive/CyKive.h>
#include <cykive/reflect/CySkalyrAdapters.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#if !defined(CYKIVE_HAS_CYSKALYR)
#error "CyKive::CySkalyr must define CYKIVE_HAS_CYSKALYR"
#endif

// The headers carry the version the package announces to CMake.
static_assert(cykive::kVersionMajor == CYKIVE_CMAKE_VERSION_MAJOR && cykive::kVersionMinor == CYKIVE_CMAKE_VERSION_MINOR &&
                  cykive::kVersionPatch == CYKIVE_CMAKE_VERSION_PATCH,
              "cykive/core/Version.h and the CMake package version differ");

namespace {

// DVec3{1.5, -0.0, +inf}, deterministic with checksum: must never change.
const uint8_t kGoldenDVec3[] = {
    0x43, 0x59, 0x4b, 0x49, 0x56, 0x45, 0x00, 0x01, 0x0c, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x42, 0x63, 0x0a, 0x27, 0x1e, 0x94, 0x95, 0x4d, 0x24, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x8c, 0x0c, 0x73, 0xf0, 0xcf, 0xa7, 0x06, 0xc0, 0x23, 0x01, 0x03, 0x01, 0x00, 0x03, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xf8, 0x3f, 0x02, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x80, 0x03, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf0, 0x7f,
};

// Transform{translation (100, -0, +inf), rotation (0, 0, 0.6, 0.8), scale 1}: must never change.
const uint8_t kGoldenTransform[] = {
    0x43, 0x59, 0x4b, 0x49, 0x56, 0x45, 0x00, 0x01, 0x0c, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x1f, 0xf4, 0xeb, 0x2a, 0x98, 0xf9, 0xde, 0xae, 0x5b, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x43, 0xdf, 0xd5, 0xf6, 0xb5, 0x0b, 0x4a, 0x78, 0x5a, 0x01, 0x03, 0x01, 0x00, 0x05, 0x1e, 0x01,
    0x04, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x02, 0x9a, 0x99, 0x19, 0x3f, 0x04, 0x00, 0x02, 0xcd, 0xcc, 0x4c, 0x3f, 0x02, 0x00, 0x05,
    0x17, 0x01, 0x03, 0x01, 0x00, 0x02, 0x00, 0x00, 0xc8, 0x42, 0x02, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x80, 0x03, 0x00, 0x02, 0x00, 0x00, 0x80, 0x7f, 0x03, 0x00, 0x05, 0x17, 0x01, 0x03, 0x01, 0x00,
    0x02, 0x00, 0x00, 0x80, 0x3f, 0x02, 0x00, 0x02, 0x00, 0x00, 0x80, 0x3f, 0x03, 0x00, 0x02, 0x00,
    0x00, 0x80, 0x3f,
};

// WorldRigidTransform{translation (4e12, -1.5e11, 250), identity}: must never change.
const uint8_t kGoldenWorldRigid[] = {
    0x43, 0x59, 0x4b, 0x49, 0x56, 0x45, 0x00, 0x01, 0x0c, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x60, 0xc0, 0x95, 0x8c, 0x92, 0x76, 0x93, 0x4f, 0x4c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x4e, 0x7f, 0xd0, 0x9e, 0xef, 0xf7, 0x04, 0xe6, 0x4b, 0x01, 0x02, 0x01, 0x00, 0x05, 0x1e, 0x01,
    0x04, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x02, 0x00, 0x00, 0x80, 0x3f, 0x02, 0x00, 0x05,
    0x23, 0x01, 0x03, 0x01, 0x00, 0x03, 0x00, 0x00, 0x00, 0xa2, 0x94, 0x1a, 0x8d, 0x42, 0x02, 0x00,
    0x03, 0x00, 0x00, 0x00, 0x2e, 0x59, 0x76, 0x41, 0xc2, 0x03, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x40, 0x6f, 0x40,
};

// Every type of lots 0, 1 and 2 (Vec3A, with CySkalyr 0.12+), with the schema name it must carry.
using Lot2 =
#if CYKIVE_CYSKALYR_HAS_VEC3A
    std::tuple<cyskalyr::Vec3A>;
#else
    std::tuple<>;
#endif
using Lots01 = std::tuple<cyskalyr::DVec3, cyskalyr::DQuat, cyskalyr::SectorCoord, cyskalyr::Vec2, cyskalyr::DVec2,
                            cyskalyr::IVec2, cyskalyr::Vec3, cyskalyr::IVec3, cyskalyr::Vec4, cyskalyr::DVec4,
                            cyskalyr::IVec4, cyskalyr::Quat, cyskalyr::Rotator, cyskalyr::Transform,
                            cyskalyr::DTransform, cyskalyr::RigidTransform, cyskalyr::DRigidTransform,
                            cyskalyr::WorldRigidTransform, cyskalyr::Mat3, cyskalyr::DMat3, cyskalyr::Mat4,
                            cyskalyr::DMat4, cyskalyr::Mat3x4, cyskalyr::DMat3x4, cyskalyr::Aabb, cyskalyr::DAabb,
                            cyskalyr::Sphere, cyskalyr::DSphere, cyskalyr::Plane, cyskalyr::DPlane, cyskalyr::Ray,
                            cyskalyr::DRay, cyskalyr::Segment, cyskalyr::DSegment, cyskalyr::Capsule,
                            cyskalyr::DCapsule, cyskalyr::Obb, cyskalyr::DObb, cyskalyr::Triangle,
                            cyskalyr::DTriangle, cyskalyr::Color, cyskalyr::Color8, cyskalyr::Hsv>;
using AllTypes = decltype(std::tuple_cat(std::declval<Lots01>(), std::declval<Lot2>()));
constexpr size_t kSchemaCount = 43 + CYKIVE_CYSKALYR_HAS_VEC3A;
constexpr std::string_view kNames[] = {
    "DVec3",     "DQuat",     "SectorCoord", "Vec2",    "DVec2",    "IVec2",          "Vec3",
    "IVec3",     "Vec4",      "DVec4",       "IVec4",   "Quat",     "Rotator",        "Transform",
    "DTransform", "RigidTransform", "DRigidTransform", "WorldRigidTransform", "Mat3", "DMat3", "Mat4",
    "DMat4",     "Mat3x4",    "DMat3x4",     "Aabb",    "DAabb",    "Sphere",         "DSphere",
    "Plane",     "DPlane",    "Ray",         "DRay",    "Segment",  "DSegment",       "Capsule",
    "DCapsule",  "Obb",       "DObb",        "Triangle", "DTriangle", "Color",        "Color8",
    "Hsv",
#if CYKIVE_CYSKALYR_HAS_VEC3A
    "Vec3A",
#endif
};
static_assert(std::size(kNames) == std::tuple_size_v<AllTypes> && std::tuple_size_v<AllTypes> == kSchemaCount);

template <typename T>
constexpr bool hasName(std::string_view shortName) {
    const std::string_view name = cykive::TypeSchema<T>::kTypeName;
    return name.size() == shortName.size() + 9 && name.substr(0, 9) == "CySkalyr." && name.substr(9) == shortName &&
           cykive::TypeSchema<T>::kVersion == 1;
}
template <size_t... I>
constexpr bool allNamed(std::index_sequence<I...>) {
    return (hasName<std::tuple_element_t<I, AllTypes>>(kNames[I]) && ...);
}
static_assert(allNamed(std::make_index_sequence<std::tuple_size_v<AllTypes>>{}),
              "every CySkalyr type of the lots has its canonical schema, version 1");

int failures = 0;

void check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

template <size_t N>
bool frozen(const cykive::Result<std::vector<uint8_t>>& bytes, const uint8_t (&golden)[N]) {
    return bytes && bytes.value().size() == N && std::equal(bytes.value().begin(), bytes.value().end(), golden);
}

// T{} (every field equal to its default; Aabb{} is the empty box) goes through binary and JSON.
template <typename T>
bool defaultRoundTrips() {
    const T value{};
    const auto bytes = cykive::BinaryWriter::writeDocument(value);
    const auto fromBinary = bytes ? cykive::BinaryReader::readDocument<T>(bytes.value()) : cykive::Result<T>(T{});
    const auto json = cykive::JsonWriter::writeToString(value);
    const auto fromJson = json ? cykive::JsonReader::readFromString<T>(json.value()) : cykive::Result<T>(T{});
    return bytes && json && fromBinary && fromJson && fromBinary.value() == value && fromJson.value() == value;
}

template <size_t... I>
int defaultRoundTripFailures(std::index_sequence<I...>) {
    return ((defaultRoundTrips<std::tuple_element_t<I, AllTypes>>() ? 0 : 1) + ...);
}

} // namespace

int main() {
    using cyskalyr::DQuat;
    using cyskalyr::DVec3;
    using cyskalyr::SectorCoord;

    const DVec3 v{1.5, -0.0, std::numeric_limits<double>::infinity()};
    check(frozen(cykive::BinaryWriter::writeDocument(v), kGoldenDVec3), "DVec3 frozen bytes");

    const cyskalyr::Transform t{cyskalyr::Vec3{100.0f, -0.0f, std::numeric_limits<float>::infinity()},
                                cyskalyr::Quat{0.0f, 0.0f, 0.6f, 0.8f}};
    check(frozen(cykive::BinaryWriter::writeDocument(t), kGoldenTransform), "Transform frozen bytes");
    const cyskalyr::WorldRigidTransform w{DVec3{4.0e12, -1.5e11, 250.0}, cyskalyr::Quat{}};
    check(frozen(cykive::BinaryWriter::writeDocument(w), kGoldenWorldRigid), "WorldRigidTransform frozen bytes");

    const DQuat q{0.0, 0.0, 0.7071067811865476, 0.7071067811865476};
    const auto qBytes = cykive::BinaryWriter::writeDocument(q);
    const auto qBack = cykive::BinaryReader::readDocument<DQuat>(qBytes.value());
    check(qBack && qBack.value() == q, "DQuat binary round trip");

    const SectorCoord s{-3, 0, (std::numeric_limits<int64_t>::max)()};
    const auto sJson = cykive::JsonWriter::writeToString(s);
    const auto sBack = cykive::JsonReader::readFromString<SectorCoord>(sJson.value());
    check(sBack && sBack.value() == s, "SectorCoord JSON round trip");

    cyskalyr::Mat4 m;
    m.c3 = cyskalyr::Vec4{5.0f, -6.0f, 7.0f, 1.0f};
    const auto mJson = cykive::JsonWriter::writeToString(m);
    const auto mBack = cykive::JsonReader::readFromString<cyskalyr::Mat4>(mJson.value());
    check(mBack && mBack.value() == m, "Mat4 JSON round trip");

    check(defaultRoundTripFailures(std::make_index_sequence<std::tuple_size_v<AllTypes>>{}) == 0,
          "T{} round trips of every type");

    std::printf("CyKive %s (CMake) / %u.%u.%u (headers), CySkalyr %s, %zu schemas\n", CYKIVE_CMAKE_VERSION,
                cykive::kVersionMajor, cykive::kVersionMinor, cykive::kVersionPatch, CYSKALYR_CMAKE_VERSION,
                kSchemaCount);
    std::printf("cykive_cyskalyr_consumer: %s\n", failures == 0 ? "OK" : "FAILED");
    return failures == 0 ? 0 : 1;
}
