// Regression tests of the canonical CySkalyr schemas (include/cykive/reflect/CySkalyrAdapters.h).
// Built only with CYKIVE_WITH_CYSKALYR=ON.
#include "cykive/CyKive.h"
#include "cykive/reflect/CySkalyrAdapters.h"
#include "TestHarness.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <type_traits>
#include <utility>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

namespace {

using namespace cykive;
using cyskalyr::DQuat;
using cyskalyr::DVec3;
using cyskalyr::SectorCoord;

// ---- Every type of the lot must have a schema: this fails to COMPILE otherwise. -----------
using CySkalyrLot0 = std::tuple<DVec3, DQuat, SectorCoord>;

template <typename Tuple, size_t... I>
consteval bool allHaveSchemas(std::index_sequence<I...>) {
    return (HasTypeSchema<std::tuple_element_t<I, Tuple>> && ...);
}
static_assert(allHaveSchemas<CySkalyrLot0>(std::make_index_sequence<std::tuple_size_v<CySkalyrLot0>>{}),
              "every CySkalyr type of the lot must have its schema in cykive/reflect/CySkalyrAdapters.h");

// Schema names are CySkalyr's stable names (CY_STABLE_TYPE_NAME), word for word.
static_assert(TypeSchema<DVec3>::kTypeName == "CySkalyr.DVec3" && TypeSchema<DVec3>::kVersion == 1);
static_assert(TypeSchema<DQuat>::kTypeName == "CySkalyr.DQuat" && TypeSchema<DQuat>::kVersion == 1);
static_assert(TypeSchema<SectorCoord>::kTypeName == "CySkalyr.SectorCoord" && TypeSchema<SectorCoord>::kVersion == 1);
static_assert(TypeSchema<DVec3>::kTypeName == cysokl::typeName<DVec3>());
static_assert(TypeSchema<DQuat>::kTypeName == cysokl::typeName<DQuat>());
static_assert(TypeSchema<SectorCoord>::kTypeName == cysokl::typeName<SectorCoord>());


// Reads the field count of the root struct of a document (header, varuint length, varuint
// version, varuint count) to check that no field is omitted.
struct HandEncoderProbe {
    static uint64_t varuint(const std::vector<uint8_t>& b, size_t& pos) {
        uint64_t v = 0;
        unsigned shift = 0;
        while (pos < b.size()) {
            const uint8_t byte = b[pos++];
            v |= static_cast<uint64_t>(byte & 0x7FU) << shift;
            if ((byte & 0x80U) == 0) break;
            shift += 7U;
        }
        return v;
    }
    uint64_t fieldCountOfRootStruct(const std::vector<uint8_t>& doc) const {
        size_t pos = kFileHeaderSize;
        (void)varuint(doc, pos); // body length
        (void)varuint(doc, pos); // schema version
        return varuint(doc, pos);
    }
};

// ---- Field table (ids, names, wire types) -------------------------------------------------
struct FieldRow {
    FieldId id;
    std::string name;
    WireType wire;
    bool operator==(const FieldRow&) const = default;
};

struct FieldTableVisitor : SchemaVisitorBase<FieldTableVisitor> {
    std::vector<FieldRow> rows;
    template <typename Owner, typename MemberT>
    void onField(FieldMeta& meta, MemberT Owner::* /*ptr*/, const MemberT* /*def*/) {
        rows.push_back(FieldRow{meta.id, meta.name, wireTypeOf<MemberT>()});
    }
};

// ---- Field defaults: every field declares the value of a default-constructed object ---------
template <typename T>
struct DefaultsVisitor : SchemaVisitorBase<DefaultsVisitor<T>> {
    const T reference{};
    int fields = 0;
    int matching = 0;
    template <typename Owner, typename MemberT>
    void onField(FieldMeta& meta, MemberT Owner::* ptr, const MemberT* def) {
        ++fields;
        if (!meta.hasDefault || def == nullptr) return;
        if constexpr (std::is_floating_point_v<MemberT>) {
            if (std::bit_cast<uint64_t>(static_cast<double>(*def)) ==
                std::bit_cast<uint64_t>(static_cast<double>(reference.*ptr))) {
                ++matching;
            }
        } else if (*def == reference.*ptr) {
            ++matching;
        }
    }
};

template <typename T>
bool defaultsMatchDefaultConstructed() {
    DefaultsVisitor<T> v;
    describeType<T>(v);
    return v.fields > 0 && v.fields == v.matching;
}

void testFieldDefaults(test::TestContext& ctx) {
    CYKIVE_CHECK(ctx, defaultsMatchDefaultConstructed<DVec3>());
    CYKIVE_CHECK(ctx, defaultsMatchDefaultConstructed<DQuat>());
    CYKIVE_CHECK(ctx, defaultsMatchDefaultConstructed<SectorCoord>());
    // Writers never omit a field equal to its default: an all-default object writes every field.
    auto bytes = BinaryWriter::writeDocument(DQuat{});
    HandEncoderProbe probe;
    CYKIVE_CHECK(ctx, bytes && probe.fieldCountOfRootStruct(bytes.value()) == 4U);
}

template <typename T>
std::vector<FieldRow> fieldTable() {
    FieldTableVisitor v;
    describeType<T>(v);
    return v.rows;
}

void testFieldTables(test::TestContext& ctx) {
    const std::vector<FieldRow> vec = {
        {1, "x", WireType::Fixed64}, {2, "y", WireType::Fixed64}, {3, "z", WireType::Fixed64}};
    CYKIVE_CHECK(ctx, fieldTable<DVec3>() == vec);
    const std::vector<FieldRow> quat = {{1, "x", WireType::Fixed64},
                                        {2, "y", WireType::Fixed64},
                                        {3, "z", WireType::Fixed64},
                                        {4, "w", WireType::Fixed64}};
    CYKIVE_CHECK(ctx, fieldTable<DQuat>() == quat);
    const std::vector<FieldRow> sector = {
        {1, "x", WireType::VarIntSigned}, {2, "y", WireType::VarIntSigned}, {3, "z", WireType::VarIntSigned}};
    CYKIVE_CHECK(ctx, fieldTable<SectorCoord>() == sector);
}

// ---- Bit-exact binary and JSON round trips --------------------------------------------------
uint64_t bits(double v) {
    return std::bit_cast<uint64_t>(v);
}

bool sameBitsOrBothNaN(double a, double b) {
    return bits(a) == bits(b) || (std::isnan(a) && std::isnan(b));
}

std::vector<double> specialDoubles() {
    using L = std::numeric_limits<double>;
    return {0.0,
            -0.0,
            1.0,
            -1.0,
            0.1,
            3.141592653589793,
            1.0e300,
            -1.0e-300,
            L::denorm_min(),
            -L::denorm_min(),
            L::min(),
            -L::min(),
            (L::max)(),
            L::lowest(),
            L::infinity(),
            -L::infinity(),
            L::quiet_NaN(),
            -L::quiet_NaN(),
            std::bit_cast<double>(0x7FF0000000000123ULL), // signalling NaN with a payload
            std::bit_cast<double>(0xFFF8000000000ABCULL)}; // negative quiet NaN with a payload
}

template <typename T>
std::optional<T> binaryRoundTrip(const T& value, bool deterministic) {
    WriteOptions wo;
    wo.deterministic = deterministic;
    auto bytes = BinaryWriter::writeDocument(value, wo);
    if (!bytes) return std::nullopt;
    auto back = BinaryReader::readDocument<T>(bytes.value());
    if (!back) return std::nullopt;
    return back.value();
}

template <typename T>
std::optional<T> jsonRoundTrip(const T& value) {
    auto text = JsonWriter::writeToString(value);
    if (!text) return std::nullopt;
    auto back = JsonReader::readFromString<T>(text.value());
    if (!back) return std::nullopt;
    return back.value();
}

void testDoubleRoundTrips(test::TestContext& ctx) {
    const std::vector<double> values = specialDoubles();
    for (size_t i = 0; i < values.size(); ++i) {
        const double a = values[i];
        const double b = values[(i + 7) % values.size()];
        const double c = values[(i + 13) % values.size()];
        const double d = values[(i + 3) % values.size()];
        const DVec3 v{a, b, c};
        const DQuat q{a, b, c, d};

        // Non-deterministic writes keep every bit, NaN sign and payload included.
        auto v1 = binaryRoundTrip(v, false);
        CYKIVE_CHECK(ctx, v1 && bits(v1->x) == bits(a) && bits(v1->y) == bits(b) && bits(v1->z) == bits(c));
        auto q1 = binaryRoundTrip(q, false);
        CYKIVE_CHECK(ctx, q1 && bits(q1->x) == bits(a) && bits(q1->y) == bits(b) && bits(q1->z) == bits(c) &&
                              bits(q1->w) == bits(d));

        // Deterministic writes (the default) keep every bit except NaN payloads (canonical NaN).
        auto v2 = binaryRoundTrip(v, true);
        CYKIVE_CHECK(ctx, v2 && sameBitsOrBothNaN(v2->x, a) && sameBitsOrBothNaN(v2->y, b) &&
                              sameBitsOrBothNaN(v2->z, c));
        auto q2 = binaryRoundTrip(q, true);
        CYKIVE_CHECK(ctx, q2 && sameBitsOrBothNaN(q2->x, a) && sameBitsOrBothNaN(q2->w, d));

        // JSON: exact for every finite value, -0.0 and infinities ({"__float":...}); NaN stays NaN.
        auto v3 = jsonRoundTrip(v);
        CYKIVE_CHECK(ctx, v3 && sameBitsOrBothNaN(v3->x, a) && sameBitsOrBothNaN(v3->y, b) &&
                              sameBitsOrBothNaN(v3->z, c));
        auto q3 = jsonRoundTrip(q);
        CYKIVE_CHECK(ctx, q3 && sameBitsOrBothNaN(q3->x, a) && sameBitsOrBothNaN(q3->y, b) &&
                              sameBitsOrBothNaN(q3->z, c) && sameBitsOrBothNaN(q3->w, d));
    }
}

void testSectorRoundTrips(test::TestContext& ctx) {
    using L = std::numeric_limits<int64_t>;
    const std::vector<int64_t> values = {0, 1, -1, 63, -64, 64, (int64_t{1} << 53) + 1, -(int64_t{1} << 53) - 1,
                                         (L::max)(), (L::min)(), (L::max)() - 1, (L::min)() + 1};
    for (size_t i = 0; i < values.size(); ++i) {
        const SectorCoord s{values[i], values[(i + 5) % values.size()], values[(i + 9) % values.size()]};
        auto b = binaryRoundTrip(s, true);
        CYKIVE_CHECK(ctx, b && *b == s);
        auto j = jsonRoundTrip(s);
        CYKIVE_CHECK(ctx, j && *j == s);
    }
}

// ---- Use inside other structures -----------------------------------------------------------
struct Anchor {
    SectorCoord sector;
    DVec3 position;
    DQuat orientation;
    std::vector<DVec3> path;
    std::optional<DQuat> target;
};
} // namespace

namespace cykive {
template <>
struct TypeSchema<Anchor> {
    static constexpr std::string_view kTypeName = "test.cyskalyr.Anchor";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("sector", &Anchor::sector);
        s.template field<2>("position", &Anchor::position);
        s.template field<3>("orientation", &Anchor::orientation);
        s.template field<4>("path", &Anchor::path);
        s.template field<5>("target", &Anchor::target);
    }
};
} // namespace cykive

namespace {

bool sameAnchor(const Anchor& a, const Anchor& b) {
    return a.sector == b.sector && a.position == b.position && a.orientation == b.orientation && a.path == b.path &&
           a.target == b.target;
}

void testNestedUse(test::TestContext& ctx) {
    Anchor a;
    a.sector = SectorCoord{-12, 7, 3};
    a.position = DVec3{1234567.891, -0.5, 6.25e9};
    a.orientation = DQuat{0.0, 0.0, 0.7071067811865476, 0.7071067811865476};
    a.path = {DVec3{1, 2, 3}, DVec3{-4, -5, -6}};
    a.target = DQuat{};

    auto bin = binaryRoundTrip(a, true);
    CYKIVE_CHECK(ctx, bin && sameAnchor(*bin, a));
    auto json = jsonRoundTrip(a);
    CYKIVE_CHECK(ctx, json && sameAnchor(*json, a));

    Anchor moved = a;
    moved.position.x += 2.0;
    moved.sector.z = 4;
    auto delta = DeltaCodec::encodeDelta(a, moved);
    CYKIVE_CHECK(ctx, delta.isOk());
    Anchor replica = a;
    CYKIVE_CHECK(ctx, delta && DeltaCodec::applyDeltaBytes(replica, delta.value()).isOk());
    CYKIVE_CHECK(ctx, sameAnchor(replica, moved));
}

// ---- Schema evolution ------------------------------------------------------------------------
// A future DVec3 (same type name, version 2) with an extra field, and an old DQuat without w.
struct FutureDVec3 {
    double x = 0, y = 0, z = 0;
    double extra = 0;
};
struct QuatWithoutW {
    double x = 0, y = 0, z = 0;
};
} // namespace

namespace cykive {
template <>
struct TypeSchema<FutureDVec3> {
    static constexpr std::string_view kTypeName = "CySkalyr.DVec3";
    static constexpr SchemaVersion kVersion = 2;
    static void describe(auto& s) {
        s.template field<1>("x", &FutureDVec3::x);
        s.template field<2>("y", &FutureDVec3::y);
        s.template field<3>("z", &FutureDVec3::z);
        s.template field<4>("extra", &FutureDVec3::extra);
    }
};
template <>
struct TypeSchema<QuatWithoutW> {
    static constexpr std::string_view kTypeName = "CySkalyr.DQuat";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("x", &QuatWithoutW::x);
        s.template field<2>("y", &QuatWithoutW::y);
        s.template field<3>("z", &QuatWithoutW::z);
    }
};
} // namespace cykive

namespace {

void testSchemaEvolution(test::TestContext& ctx) {
    // An unknown field written by a newer schema is skipped.
    const FutureDVec3 future{1.0, -2.0, 3.5, 99.0};
    auto bytes = BinaryWriter::writeDocument(future);
    CYKIVE_CHECK(ctx, bytes.isOk());
    auto read = BinaryReader::readDocument<DVec3>(bytes.value());
    CYKIVE_CHECK(ctx, read.isOk());
    CYKIVE_CHECK(ctx, read && read.value() == DVec3(1.0, -2.0, 3.5));
    auto readJson = JsonReader::readFromString<DVec3>(JsonWriter::writeToString(future).value());
    CYKIVE_CHECK(ctx, readJson && readJson.value() == DVec3(1.0, -2.0, 3.5));

    // A missing w reads as 1 (the identity), even into an existing value.
    auto oldBytes = BinaryWriter::writeDocument(QuatWithoutW{0.0, 0.0, 0.0});
    DQuat q{0.5, 0.5, 0.5, 0.5};
    CYKIVE_CHECK(ctx, BinaryReader::readDocument(oldBytes.value(), q).isOk());
    CYKIVE_CHECK(ctx, q == DQuat(0.0, 0.0, 0.0, 1.0));
}

// ---- Frozen bytes ----------------------------------------------------------------------------
// These documents must never change: they are what every Cyngine library writes for these values.
// Generated once by BinaryWriter (deterministic, checksum) and cross-checked below against an
// encoder written by hand from the format specification.
// clang-format off
const uint8_t kGoldenDVec3[] = { // DVec3{1.5, -0.0, +inf}
    0x43, 0x59, 0x4b, 0x49, 0x56, 0x45, 0x00, 0x01, 0x0c, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x42, 0x63, 0x0a, 0x27, 0x1e, 0x94, 0x95, 0x4d, 0x24, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x8c, 0x0c, 0x73, 0xf0, 0xcf, 0xa7, 0x06, 0xc0, 0x23, 0x01, 0x03, 0x01, 0x00, 0x03, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xf8, 0x3f, 0x02, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x80, 0x03, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf0, 0x7f,
};
const uint8_t kGoldenDQuat[] = { // DQuat{0.25, -0.5, 0.75, 1.0}
    0x43, 0x59, 0x4b, 0x49, 0x56, 0x45, 0x00, 0x01, 0x0c, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x92, 0x4a, 0xe5, 0x8a, 0xf2, 0x5e, 0xc3, 0x6a, 0x2f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x3e, 0xdc, 0x7a, 0xa6, 0x27, 0x20, 0x9a, 0xa0, 0x2e, 0x01, 0x04, 0x01, 0x00, 0x03, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xd0, 0x3f, 0x02, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xe0,
    0xbf, 0x03, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xe8, 0x3f, 0x04, 0x00, 0x03, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0xf0, 0x3f,
};
const uint8_t kGoldenSector[] = { // SectorCoord{-1, 0, INT64_MAX}
    0x43, 0x59, 0x4b, 0x49, 0x56, 0x45, 0x00, 0x01, 0x0c, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x3f, 0xac, 0x70, 0x51, 0x60, 0x57, 0x9d, 0x4f, 0x18, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xd2, 0xfb, 0xa8, 0xa8, 0xca, 0x97, 0x32, 0x72, 0x17, 0x01, 0x03, 0x01, 0x00, 0x01, 0x01, 0x02,
    0x00, 0x01, 0x00, 0x03, 0x00, 0x01, 0xfe, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x01,
};
// clang-format on
const std::string_view kGoldenDVec3Json =
    R"({"__type":"CySkalyr.DVec3","__version":1,"x":1.5,"y":-0.0,"z":{"__float":"Infinity"}})";

// Independent encoder: [40-byte header][varuint bodyLen][varuint version][varuint count]
// [le16 id][u8 wire type][payload]...
struct HandEncoder {
    std::vector<uint8_t> body;
    uint64_t fields = 0;
    static void varuint(std::vector<uint8_t>& out, uint64_t v) {
        while (v >= 0x80U) {
            out.push_back(static_cast<uint8_t>(v | 0x80U));
            v >>= 7U;
        }
        out.push_back(static_cast<uint8_t>(v));
    }
    void header(uint16_t id, WireType wt) {
        body.push_back(static_cast<uint8_t>(id & 0xFFU));
        body.push_back(static_cast<uint8_t>(id >> 8U));
        body.push_back(static_cast<uint8_t>(wt));
        ++fields;
    }
    void f64(uint16_t id, double v) {
        header(id, WireType::Fixed64);
        const uint64_t b = bits(v);
        for (unsigned i = 0; i < 8; ++i) body.push_back(static_cast<uint8_t>(b >> (8U * i)));
    }
    void i64(uint16_t id, int64_t v) {
        header(id, WireType::VarIntSigned);
        varuint(body, (static_cast<uint64_t>(v) << 1U) ^ static_cast<uint64_t>(v >> 63));
    }
    std::vector<uint8_t> document(std::string_view typeName) const {
        std::vector<uint8_t> structBody;
        varuint(structBody, 1); // schema version
        varuint(structBody, fields);
        structBody.insert(structBody.end(), body.begin(), body.end());
        std::vector<uint8_t> payload;
        varuint(payload, structBody.size());
        payload.insert(payload.end(), structBody.begin(), structBody.end());
        FileHeader h;
        h.flags = HeaderFlags::Deterministic | HeaderFlags::HasChecksum;
        h.rootSchemaVersion = 1;
        h.rootTypeId = typeIdFromName(typeName);
        h.payloadSize = payload.size();
        h.checksumXxh64 = xxh64(payload.data(), payload.size(), 0ULL);
        std::vector<uint8_t> out(kFileHeaderSize);
        encodeFileHeader(h, out.data());
        out.insert(out.end(), payload.begin(), payload.end());
        return out;
    }
};

bool equalsArray(const std::vector<uint8_t>& v, const uint8_t* a, size_t n) {
    return v.size() == n && std::equal(v.begin(), v.end(), a);
}

// CYKIVE_DUMP_GOLDEN=1 prints the documents (only used to create the frozen arrays once).
bool dumpRequested() {
#if defined(_MSC_VER)
    char* value = nullptr;
    size_t length = 0;
    const bool set = _dupenv_s(&value, &length, "CYKIVE_DUMP_GOLDEN") == 0 && value != nullptr;
    std::free(value);
    return set;
#else
    return std::getenv("CYKIVE_DUMP_GOLDEN") != nullptr;
#endif
}

void dumpIfRequested(const char* name, const std::vector<uint8_t>& bytes) {
    if (!dumpRequested()) return;
    std::printf("const uint8_t %s[] = {", name);
    for (size_t i = 0; i < bytes.size(); ++i) {
        std::printf("%s0x%02x,", (i % 16 == 0) ? "\n    " : " ", bytes[i]);
    }
    std::printf("\n};\n");
}

void testFrozenBytes(test::TestContext& ctx) {
    const DVec3 v{1.5, -0.0, std::numeric_limits<double>::infinity()};
    const DQuat q{0.25, -0.5, 0.75, 1.0};
    const SectorCoord s{-1, 0, (std::numeric_limits<int64_t>::max)()};

    HandEncoder hv;
    hv.f64(1, v.x);
    hv.f64(2, v.y);
    hv.f64(3, v.z);
    HandEncoder hq;
    hq.f64(1, q.x);
    hq.f64(2, q.y);
    hq.f64(3, q.z);
    hq.f64(4, q.w);
    HandEncoder hs;
    hs.i64(1, s.x);
    hs.i64(2, s.y);
    hs.i64(3, s.z);

    const auto wv = BinaryWriter::writeDocument(v).value();
    const auto wq = BinaryWriter::writeDocument(q).value();
    const auto ws = BinaryWriter::writeDocument(s).value();
    dumpIfRequested("kGoldenDVec3", wv);
    dumpIfRequested("kGoldenDQuat", wq);
    dumpIfRequested("kGoldenSector", ws);

    // The writer follows the specification...
    CYKIVE_CHECK(ctx, wv == hv.document("CySkalyr.DVec3"));
    CYKIVE_CHECK(ctx, wq == hq.document("CySkalyr.DQuat"));
    CYKIVE_CHECK(ctx, ws == hs.document("CySkalyr.SectorCoord"));
    // ...and produces exactly the frozen bytes, on every platform and endianness mode.
    CYKIVE_CHECK(ctx, equalsArray(wv, kGoldenDVec3, sizeof(kGoldenDVec3)));
    CYKIVE_CHECK(ctx, equalsArray(wq, kGoldenDQuat, sizeof(kGoldenDQuat)));
    CYKIVE_CHECK(ctx, equalsArray(ws, kGoldenSector, sizeof(kGoldenSector)));

    // Frozen documents still read back to the same values.
    auto rv = BinaryReader::readDocument<DVec3>(std::span<const uint8_t>(kGoldenDVec3, sizeof(kGoldenDVec3)));
    CYKIVE_CHECK(ctx, rv && bits(rv.value().x) == bits(v.x) && bits(rv.value().y) == bits(v.y) &&
                          bits(rv.value().z) == bits(v.z));
    auto rs = BinaryReader::readDocument<SectorCoord>(std::span<const uint8_t>(kGoldenSector, sizeof(kGoldenSector)));
    CYKIVE_CHECK(ctx, rs && rs.value() == s);

    JsonWriteOptions compact;
    compact.pretty = false;
    const auto json = JsonWriter::writeToString(v, compact);
    if (dumpRequested() && json) std::printf("%s\n", json.value().c_str());
    CYKIVE_CHECK(ctx, json && json.value() == kGoldenDVec3Json);
}

} // namespace

int main() {
    test::TestContext ctx;
    testFieldTables(ctx);
    testFieldDefaults(ctx);
    testDoubleRoundTrips(ctx);
    testSectorRoundTrips(ctx);
    testNestedUse(ctx);
    testSchemaEvolution(ctx);
    testFrozenBytes(ctx);
    return ctx.summary("CySkalyrAdapters");
}
