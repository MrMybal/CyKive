// Consumer of the installed CyKive::CySkalyr adapter: the canonical schemas are found through
// the package and produce the frozen bytes of tests/CySkalyrAdaptersRegression.cpp.
#include <cykive/CyKive.h>
#include <cykive/reflect/CySkalyrAdapters.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <limits>

#if !defined(CYKIVE_HAS_CYSKALYR)
#error "CyKive::CySkalyr must define CYKIVE_HAS_CYSKALYR"
#endif

namespace {

// DVec3{1.5, -0.0, +inf}, deterministic with checksum: must never change.
const uint8_t kGoldenDVec3[] = {
    0x43, 0x59, 0x4b, 0x49, 0x56, 0x45, 0x00, 0x01, 0x0c, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x42, 0x63, 0x0a, 0x27, 0x1e, 0x94, 0x95, 0x4d, 0x24, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x8c, 0x0c, 0x73, 0xf0, 0xcf, 0xa7, 0x06, 0xc0, 0x23, 0x01, 0x03, 0x01, 0x00, 0x03, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xf8, 0x3f, 0x02, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x80, 0x03, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf0, 0x7f,
};

int failures = 0;

void check(bool condition, const char* what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

} // namespace

int main() {
    using cyskalyr::DQuat;
    using cyskalyr::DVec3;
    using cyskalyr::SectorCoord;

    const DVec3 v{1.5, -0.0, std::numeric_limits<double>::infinity()};
    const auto bytes = cykive::BinaryWriter::writeDocument(v);
    check(bytes.isOk(), "write DVec3");
    check(bytes && bytes.value().size() == sizeof(kGoldenDVec3) &&
              std::equal(bytes.value().begin(), bytes.value().end(), kGoldenDVec3),
          "DVec3 frozen bytes");

    const DQuat q{0.0, 0.0, 0.7071067811865476, 0.7071067811865476};
    const auto qBytes = cykive::BinaryWriter::writeDocument(q);
    const auto qBack = cykive::BinaryReader::readDocument<DQuat>(qBytes.value());
    check(qBack && qBack.value() == q, "DQuat binary round trip");

    const SectorCoord s{-3, 0, (std::numeric_limits<int64_t>::max)()};
    const auto sJson = cykive::JsonWriter::writeToString(s);
    const auto sBack = cykive::JsonReader::readFromString<SectorCoord>(sJson.value());
    check(sBack && sBack.value() == s, "SectorCoord JSON round trip");

    check(cykive::TypeSchema<DVec3>::kTypeName == "CySkalyr.DVec3", "stable schema name");

    std::printf("cykive_cyskalyr_consumer: %s\n", failures == 0 ? "OK" : "FAILED");
    return failures == 0 ? 0 : 1;
}
