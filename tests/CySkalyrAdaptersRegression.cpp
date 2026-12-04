// Regression tests of the canonical CySkalyr schemas (include/cykive/reflect/CySkalyrAdapters.h).
// Built only with CYKIVE_WITH_CYSKALYR=ON.
#include "cykive/CyKive.h"
#include "cykive/reflect/CySkalyrAdapters.h"
#include "TestHarness.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace cykive;
using cyskalyr::DQuat;
using cyskalyr::DVec3;
using cyskalyr::SectorCoord;

// ---- Every type of the lots must have a schema: this fails to COMPILE otherwise. ----------
using CySkalyrLot0 = std::tuple<DVec3, DQuat, SectorCoord>;
using CySkalyrLot1 = std::tuple<cyskalyr::Vec2, cyskalyr::DVec2, cyskalyr::IVec2, cyskalyr::Vec3, cyskalyr::IVec3,
                                cyskalyr::Vec4, cyskalyr::DVec4, cyskalyr::IVec4, cyskalyr::Quat, cyskalyr::Rotator,
                                cyskalyr::Transform, cyskalyr::DTransform, cyskalyr::RigidTransform,
                                cyskalyr::DRigidTransform, cyskalyr::WorldRigidTransform, cyskalyr::Mat3,
                                cyskalyr::DMat3, cyskalyr::Mat4, cyskalyr::DMat4, cyskalyr::Mat3x4, cyskalyr::DMat3x4,
                                cyskalyr::Aabb, cyskalyr::DAabb, cyskalyr::Sphere, cyskalyr::DSphere, cyskalyr::Plane,
                                cyskalyr::DPlane, cyskalyr::Ray, cyskalyr::DRay, cyskalyr::Segment, cyskalyr::DSegment,
                                cyskalyr::Capsule, cyskalyr::DCapsule, cyskalyr::Obb, cyskalyr::DObb,
                                cyskalyr::Triangle, cyskalyr::DTriangle, cyskalyr::Color, cyskalyr::Color8,
                                cyskalyr::Hsv>;
static_assert(std::tuple_size_v<CySkalyrLot1> == 40, "lot 1 has 40 types");
#if CYKIVE_CYSKALYR_HAS_VEC3A
using CySkalyrLot2 = std::tuple<cyskalyr::Vec3A>; // CySkalyr 0.12+
#else
using CySkalyrLot2 = std::tuple<>;
#endif
using AllCySkalyrTypes = decltype(std::tuple_cat(std::declval<CySkalyrLot0>(), std::declval<CySkalyrLot1>(),
                                                 std::declval<CySkalyrLot2>()));

template <typename Tuple, size_t... I>
consteval bool allHaveSchemas(std::index_sequence<I...>) {
    return (HasTypeSchema<std::tuple_element_t<I, Tuple>> && ...);
}
static_assert(allHaveSchemas<AllCySkalyrTypes>(std::make_index_sequence<std::tuple_size_v<AllCySkalyrTypes>>{}),
              "every CySkalyr type of the lots must have its schema in cykive/reflect/CySkalyrAdapters.h");

// Schema names are CySkalyr's stable names (CY_STABLE_TYPE_NAME), word for word, version 1.
constexpr std::string_view kExpectedNames[] = {
    "CySkalyr.DVec3",          "CySkalyr.DQuat",           "CySkalyr.SectorCoord",
    "CySkalyr.Vec2",           "CySkalyr.DVec2",           "CySkalyr.IVec2",
    "CySkalyr.Vec3",           "CySkalyr.IVec3",           "CySkalyr.Vec4",
    "CySkalyr.DVec4",          "CySkalyr.IVec4",           "CySkalyr.Quat",
    "CySkalyr.Rotator",        "CySkalyr.Transform",       "CySkalyr.DTransform",
    "CySkalyr.RigidTransform", "CySkalyr.DRigidTransform", "CySkalyr.WorldRigidTransform",
    "CySkalyr.Mat3",           "CySkalyr.DMat3",           "CySkalyr.Mat4",
    "CySkalyr.DMat4",          "CySkalyr.Mat3x4",          "CySkalyr.DMat3x4",
    "CySkalyr.Aabb",           "CySkalyr.DAabb",           "CySkalyr.Sphere",
    "CySkalyr.DSphere",        "CySkalyr.Plane",           "CySkalyr.DPlane",
    "CySkalyr.Ray",            "CySkalyr.DRay",            "CySkalyr.Segment",
    "CySkalyr.DSegment",       "CySkalyr.Capsule",         "CySkalyr.DCapsule",
    "CySkalyr.Obb",            "CySkalyr.DObb",            "CySkalyr.Triangle",
    "CySkalyr.DTriangle",      "CySkalyr.Color",           "CySkalyr.Color8",
    "CySkalyr.Hsv",
#if CYKIVE_CYSKALYR_HAS_VEC3A
    "CySkalyr.Vec3A",
#endif
};
static_assert(std::size(kExpectedNames) == std::tuple_size_v<AllCySkalyrTypes>);

template <size_t... I>
consteval bool namesAreStable(std::index_sequence<I...>) {
    return ((TypeSchema<std::tuple_element_t<I, AllCySkalyrTypes>>::kTypeName == kExpectedNames[I] &&
             TypeSchema<std::tuple_element_t<I, AllCySkalyrTypes>>::kTypeName ==
                 cysokl::typeName<std::tuple_element_t<I, AllCySkalyrTypes>>() &&
             TypeSchema<std::tuple_element_t<I, AllCySkalyrTypes>>::kVersion == 1) &&
            ...);
}
static_assert(namesAreStable(std::make_index_sequence<std::tuple_size_v<AllCySkalyrTypes>>{}),
              "schema names must be the CySkalyr stable names, version 1");

// The layout guard of the header: it accepts the real members of a type and rejects another order
// or another member type (a wrong member count does not even compile).
namespace guard = cykive::detail::cyskalyr_schema;
using V3 = cyskalyr::Vec3;
static_assert(guard::hasExactly<V3, guard::Member<float, &V3::x>, guard::Member<float, &V3::y>,
                                guard::Member<float, &V3::z>>());
static_assert(!guard::hasExactly<V3, guard::Member<float, &V3::x>, guard::Member<float, &V3::z>,
                                 guard::Member<float, &V3::y>>(),
              "another member order must be rejected");
static_assert(!guard::hasExactly<V3, guard::Member<double, &V3::x>, guard::Member<float, &V3::y>,
                                 guard::Member<float, &V3::z>>(),
              "another member type must be rejected");
using WRT = cyskalyr::WorldRigidTransform;
static_assert(!guard::hasExactly<WRT, guard::Member<cyskalyr::DVec3, &WRT::translation>,
                                 guard::Member<cyskalyr::Quat, &WRT::rotation>>(),
              "rotation comes first in WorldRigidTransform");
#if CYKIVE_CYSKALYR_HAS_VEC3A
using V3A = cyskalyr::Vec3A;
static_assert(guard::hasExactly<V3A, guard::Member<float, &V3A::x>, guard::Member<float, &V3A::y>,
                                guard::Member<float, &V3A::z>, guard::Member<float, &V3A::padding>>(),
              "the guard of Vec3A names its four members, padding included");
#endif

// Calls f.template operator()<T>() for every type T of the tuple.
template <typename Tuple, typename F>
void forEachType(F&& f) {
    [&]<size_t... I>(std::index_sequence<I...>) {
        (f.template operator()<std::tuple_element_t<I, Tuple>>(), ...);
    }(std::make_index_sequence<std::tuple_size_v<Tuple>>{});
}

// A failed check names the type it was about.
void checkType(test::TestContext& ctx, bool condition, std::string_view type, const char* what, int line) {
    const std::string label = std::string(type) + ": " + what;
    ctx.check(condition, label.c_str(), __FILE__, line);
}
#define CHECK_TYPE(T, condition) checkType(ctx, (condition), TypeSchema<T>::kTypeName, #condition, __LINE__)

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

// ---- Field table (ids, names, wire types, nested schema names) ------------------------------
struct FieldRow {
    FieldId id;
    std::string name;
    WireType wire;
    std::string nested; // schema name of a nested struct, empty for a scalar
    bool operator==(const FieldRow&) const = default;
};

struct FieldTableVisitor : SchemaVisitorBase<FieldTableVisitor> {
    std::vector<FieldRow> rows;
    template <typename Owner, typename MemberT>
    void onField(FieldMeta& meta, MemberT Owner::* /*ptr*/, const MemberT* /*def*/) {
        std::string nested;
        if constexpr (HasTypeSchema<MemberT>) nested = std::string(TypeSchema<MemberT>::kTypeName);
        rows.push_back(FieldRow{meta.id, meta.name, wireTypeOf<MemberT>(), nested});
    }
};

template <typename T>
std::vector<FieldRow> fieldTable() {
    FieldTableVisitor v;
    describeType<T>(v);
    return v.rows;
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

// ---- Scalar leaves of a value (walks the schemas, nested structs included) -------------------
template <typename T, typename Fn>
void visitLeaves(T& value, Fn& fn);

template <typename Fn>
struct LeafWalker : SchemaVisitorBase<LeafWalker<Fn>> {
    void* object;
    Fn* fn;
    LeafWalker(void* o, Fn* f) : object(o), fn(f) {}
    template <typename Owner, typename MemberT>
    void onField(FieldMeta& /*meta*/, MemberT Owner::* ptr, const MemberT* /*def*/) {
        visitLeaves(static_cast<Owner*>(object)->*ptr, *fn);
    }
};

template <typename T, typename Fn>
void visitLeaves(T& value, Fn& fn) {
    if constexpr (std::is_arithmetic_v<T>) {
        fn(value);
    } else {
        LeafWalker<Fn> walker(&value, &fn);
        describeType<T>(walker);
    }
}

// One scalar, as its exact bits: kind 0 integer, 1 f32, 2 f64.
struct Leaf {
    uint8_t kind;
    uint64_t bits;
    bool operator==(const Leaf&) const = default;
};

template <typename T>
std::vector<Leaf> leaves(const T& value) {
    T copy = value; // trivially copyable: the bits are kept, NaN payloads included
    std::vector<Leaf> out;
    auto collect = [&out](auto& x) {
        using X = std::remove_cvref_t<decltype(x)>;
        if constexpr (std::is_same_v<X, float>) {
            out.push_back(Leaf{1, std::bit_cast<uint32_t>(x)});
        } else if constexpr (std::is_same_v<X, double>) {
            out.push_back(Leaf{2, std::bit_cast<uint64_t>(x)});
        } else {
            out.push_back(Leaf{0, static_cast<uint64_t>(static_cast<int64_t>(x))});
        }
    };
    visitLeaves(copy, collect);
    return out;
}

bool isNaNLeaf(const Leaf& l) {
    if (l.kind == 1) return (l.bits & 0x7F800000U) == 0x7F800000U && (l.bits & 0x007FFFFFU) != 0;
    if (l.kind == 2) return (l.bits & 0x7FF0000000000000ULL) == 0x7FF0000000000000ULL && (l.bits & 0x000FFFFFFFFFFFFFULL) != 0;
    return false;
}

// What deterministic binary and JSON give back: every NaN becomes the canonical quiet NaN.
std::vector<Leaf> canonicalNaN(std::vector<Leaf> l) {
    for (Leaf& x : l) {
        if (isNaNLeaf(x)) x.bits = x.kind == 1 ? kCanonicalNaN32Bits : kCanonicalNaN64Bits;
    }
    return l;
}

// Leaves of each top-level field, in field order.
struct FieldLeavesVisitor : SchemaVisitorBase<FieldLeavesVisitor> {
    const void* object;
    std::vector<std::vector<Leaf>> fields;
    explicit FieldLeavesVisitor(const void* o) : object(o) {}
    template <typename Owner, typename MemberT>
    void onField(FieldMeta& /*meta*/, MemberT Owner::* ptr, const MemberT* /*def*/) {
        fields.push_back(leaves(static_cast<const Owner*>(object)->*ptr));
    }
};

template <typename T>
std::vector<std::vector<Leaf>> fieldLeaves(const T& value) {
    FieldLeavesVisitor v(&value);
    describeType<T>(v);
    return v.fields;
}

// ---- Field defaults: every field declares the value of a default-constructed object ---------
template <typename T>
struct DefaultsVisitor : SchemaVisitorBase<DefaultsVisitor<T>> {
    const T reference{};
    int fields = 0;
    int matching = 0;
    template <typename Owner, typename MemberT>
    void onField(FieldMeta& meta, MemberT Owner::* ptr, const MemberT* def) {
        ++fields;
        if (meta.hasDefault && def != nullptr && leaves(*def) == leaves(reference.*ptr)) ++matching;
    }
};

template <typename T>
bool defaultsMatchDefaultConstructed() {
    DefaultsVisitor<T> v;
    describeType<T>(v);
    return v.fields > 0 && v.fields == v.matching;
}

// ---- Samples: every scalar slot gets every special value over the samples k = 0..19 -----------
std::vector<float> specialFloats() {
    using L = std::numeric_limits<float>;
    return {0.0f,
            -0.0f,
            1.0f,
            -1.0f,
            0.1f,
            3.14159265f,
            1.0e38f,
            std::bit_cast<float>(0x00400000U), // denormal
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
            std::bit_cast<float>(0x7F800123U),  // signalling NaN with a payload
            std::bit_cast<float>(0xFFC00ABCU)}; // negative quiet NaN with a payload
}

std::vector<int32_t> specialInt32s() {
    using L = std::numeric_limits<int32_t>;
    return {0, 1, -1, 63, -64, 64, 1000000, -1000000, (L::max)(), (L::min)(), (L::max)() - 1, (L::min)() + 1};
}

std::vector<int64_t> specialInt64s() {
    using L = std::numeric_limits<int64_t>;
    return {0, 1, -1, 63, -64, 64, (int64_t{1} << 53) + 1, -(int64_t{1} << 53) - 1,
            (L::max)(), (L::min)(), (L::max)() - 1, (L::min)() + 1};
}

std::vector<uint8_t> specialUint8s() {
    return {0, 1, 127, 128, 254, 255};
}

constexpr size_t kSampleCount = 20;

struct SampleFiller {
    size_t k;
    size_t slot = 0;
    template <typename X>
    void operator()(X& x) {
        const size_t i = k + 7 * slot++;
        if constexpr (std::is_same_v<X, float>) {
            static const std::vector<float> v = specialFloats();
            x = v[i % v.size()];
        } else if constexpr (std::is_same_v<X, double>) {
            static const std::vector<double> v = specialDoubles();
            x = v[i % v.size()];
        } else if constexpr (std::is_same_v<X, int32_t>) {
            static const std::vector<int32_t> v = specialInt32s();
            x = v[i % v.size()];
        } else if constexpr (std::is_same_v<X, int64_t>) {
            static const std::vector<int64_t> v = specialInt64s();
            x = v[i % v.size()];
        } else {
            static_assert(std::is_same_v<X, uint8_t>, "unexpected scalar type in a CySkalyr schema");
            static const std::vector<uint8_t> v = specialUint8s();
            x = v[i % v.size()];
        }
    }
};

template <typename T>
T sample(size_t k) {
    T value{};
    SampleFiller filler{k};
    visitLeaves(value, filler);
    return value;
}

// ---- Independent encoder, written from the format specification ------------------------------
// struct = [varuint bodyLen][varuint version][varuint count] then per field
// [le16 id][u8 wire type][payload]; f32 / f64 little-endian (canonical NaN when deterministic),
// signed integers zigzag varint, unsigned integers varint, nested struct = struct.
void putVaruint(std::vector<uint8_t>& out, uint64_t v) {
    while (v >= 0x80U) {
        out.push_back(static_cast<uint8_t>(v | 0x80U));
        v >>= 7U;
    }
    out.push_back(static_cast<uint8_t>(v));
}

template <typename T>
void specValue(const T& value, bool deterministic, std::vector<uint8_t>& out);

struct SpecFieldsVisitor : SchemaVisitorBase<SpecFieldsVisitor> {
    const void* object;
    bool deterministic;
    std::vector<uint8_t> fields;
    uint64_t count = 0;
    SpecFieldsVisitor(const void* o, bool det) : object(o), deterministic(det) {}
    template <typename Owner, typename MemberT>
    void onField(FieldMeta& meta, MemberT Owner::* ptr, const MemberT* /*def*/) {
        fields.push_back(static_cast<uint8_t>(meta.id & 0xFFU));
        fields.push_back(static_cast<uint8_t>(meta.id >> 8U));
        fields.push_back(static_cast<uint8_t>(wireTypeOf<MemberT>()));
        ++count;
        specValue(static_cast<const Owner*>(object)->*ptr, deterministic, fields);
    }
};

template <typename T>
std::vector<uint8_t> specStruct(const T& value, bool deterministic) {
    SpecFieldsVisitor v(&value, deterministic);
    describeType<T>(v);
    std::vector<uint8_t> body;
    putVaruint(body, TypeSchema<T>::kVersion);
    putVaruint(body, v.count);
    body.insert(body.end(), v.fields.begin(), v.fields.end());
    std::vector<uint8_t> out;
    putVaruint(out, body.size());
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

template <typename T>
void specValue(const T& value, bool deterministic, std::vector<uint8_t>& out) {
    if constexpr (std::is_same_v<T, float>) {
        uint32_t b = std::bit_cast<uint32_t>(value);
        if (deterministic && std::isnan(value)) b = kCanonicalNaN32Bits;
        for (unsigned i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(b >> (8U * i)));
    } else if constexpr (std::is_same_v<T, double>) {
        uint64_t b = std::bit_cast<uint64_t>(value);
        if (deterministic && std::isnan(value)) b = kCanonicalNaN64Bits;
        for (unsigned i = 0; i < 8; ++i) out.push_back(static_cast<uint8_t>(b >> (8U * i)));
    } else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) {
        const auto v = static_cast<int64_t>(value);
        putVaruint(out, (static_cast<uint64_t>(v) << 1U) ^ static_cast<uint64_t>(v >> 63));
    } else if constexpr (std::is_integral_v<T>) {
        putVaruint(out, static_cast<uint64_t>(value));
    } else {
        const std::vector<uint8_t> s = specStruct(value, deterministic);
        out.insert(out.end(), s.begin(), s.end());
    }
}

template <typename T>
std::vector<uint8_t> specDocument(const T& value) {
    const std::vector<uint8_t> payload = specStruct(value, true);
    FileHeader h;
    h.flags = HeaderFlags::Deterministic | HeaderFlags::HasChecksum;
    h.rootSchemaVersion = TypeSchema<T>::kVersion;
    h.rootTypeId = typeIdFromName(TypeSchema<T>::kTypeName);
    h.payloadSize = payload.size();
    h.checksumXxh64 = xxh64(payload.data(), payload.size(), 0ULL);
    std::vector<uint8_t> out(kFileHeaderSize);
    encodeFileHeader(h, out.data());
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

// ---- Documents with one field missing ----------------------------------------------------------
uint64_t readVaruint(const std::vector<uint8_t>& b, size_t& pos) {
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

// The same document without the index-th field of its root struct (header and checksum redone).
std::optional<std::vector<uint8_t>> withoutRootField(const std::vector<uint8_t>& doc, size_t index) {
    FileHeader h;
    if (!decodeFileHeader(doc, h)) return std::nullopt;
    size_t pos = kFileHeaderSize;
    (void)readVaruint(doc, pos); // body length
    const uint64_t version = readVaruint(doc, pos);
    const uint64_t count = readVaruint(doc, pos);
    std::vector<uint8_t> kept;
    for (uint64_t i = 0; i < count; ++i) {
        const size_t start = pos;
        if (pos + 3 > doc.size()) return std::nullopt;
        const auto wire = static_cast<WireType>(doc[pos + 2]);
        pos += 3;
        switch (wire) {
            case WireType::Fixed32: pos += 4; break;
            case WireType::Fixed64: pos += 8; break;
            case WireType::VarIntSigned:
            case WireType::VarIntUnsigned: (void)readVaruint(doc, pos); break;
            case WireType::Struct: {
                const uint64_t len = readVaruint(doc, pos);
                pos += static_cast<size_t>(len);
                break;
            }
            default: return std::nullopt;
        }
        if (pos > doc.size()) return std::nullopt;
        if (i != index) kept.insert(kept.end(), doc.begin() + static_cast<std::ptrdiff_t>(start),
                                    doc.begin() + static_cast<std::ptrdiff_t>(pos));
    }
    if (index >= count) return std::nullopt;
    std::vector<uint8_t> body;
    putVaruint(body, version);
    putVaruint(body, count - 1);
    body.insert(body.end(), kept.begin(), kept.end());
    std::vector<uint8_t> payload;
    putVaruint(payload, body.size());
    payload.insert(payload.end(), body.begin(), body.end());
    h.payloadSize = payload.size();
    h.checksumXxh64 = xxh64(payload.data(), payload.size(), 0ULL);
    std::vector<uint8_t> out(kFileHeaderSize);
    encodeFileHeader(h, out.data());
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

// The same compact JSON object without its top-level key `name`.
std::optional<std::string> withoutJsonKey(const std::string& json, std::string_view name) {
    const std::string needle = "\"" + std::string(name) + "\":";
    int depth = 0;
    bool inString = false;
    for (size_t i = 0; i < json.size(); ++i) {
        const char c = json[i];
        if (inString) {
            if (c == '\\') ++i;
            else if (c == '"') inString = false;
            continue;
        }
        if (c == '"') {
            if (depth == 1 && json.compare(i, needle.size(), needle) == 0) {
                size_t j = i + needle.size();
                int d = 0;
                bool s = false;
                for (; j < json.size(); ++j) {
                    const char e = json[j];
                    if (s) {
                        if (e == '\\') ++j;
                        else if (e == '"') s = false;
                        continue;
                    }
                    if (e == '"') s = true;
                    else if (e == '{' || e == '[') ++d;
                    else if (e == '}' || e == ']') {
                        if (d == 0) break;
                        --d;
                    } else if (e == ',' && d == 0) break;
                }
                if (j >= json.size()) return std::nullopt;
                if (json[j] == ',') return json.substr(0, i) + json.substr(j + 1);
                size_t start = i;
                if (start > 0 && json[start - 1] == ',') --start;
                return json.substr(0, start) + json.substr(j);
            }
            inString = true;
            continue;
        }
        if (c == '{' || c == '[') ++depth;
        else if (c == '}' || c == ']') --depth;
    }
    return std::nullopt;
}

// ---- Tests over every type -------------------------------------------------------------------
std::vector<FieldRow> scalars(std::initializer_list<const char*> names, WireType wire) {
    std::vector<FieldRow> rows;
    FieldId id = 1;
    for (const char* n : names) rows.push_back(FieldRow{id++, n, wire, ""});
    return rows;
}
FieldRow sub(FieldId id, const char* name, const char* nested) {
    return FieldRow{id, name, WireType::Struct, nested};
}
FieldRow one(FieldId id, const char* name, WireType wire) {
    return FieldRow{id, name, wire, ""};
}

std::vector<FieldRow> expectedTable(std::string_view type) {
    constexpr WireType F32 = WireType::Fixed32;
    constexpr WireType F64 = WireType::Fixed64;
    constexpr WireType VS = WireType::VarIntSigned;
    constexpr WireType VU = WireType::VarIntUnsigned;
    const std::string_view prefix = "CySkalyr.";
    const std::string_view t = type.substr(prefix.size());
    if (t == "DVec3") return scalars({"x", "y", "z"}, F64);
    if (t == "DQuat") return scalars({"x", "y", "z", "w"}, F64);
    if (t == "SectorCoord") return scalars({"x", "y", "z"}, VS);
    if (t == "Vec2") return scalars({"x", "y"}, F32);
    if (t == "DVec2") return scalars({"x", "y"}, F64);
    if (t == "IVec2") return scalars({"x", "y"}, VS);
    if (t == "Vec3" || t == "Vec3A") return scalars({"x", "y", "z"}, F32);
    if (t == "IVec3") return scalars({"x", "y", "z"}, VS);
    if (t == "Vec4" || t == "Quat") return scalars({"x", "y", "z", "w"}, F32);
    if (t == "DVec4") return scalars({"x", "y", "z", "w"}, F64);
    if (t == "IVec4") return scalars({"x", "y", "z", "w"}, VS);
    if (t == "Rotator") return scalars({"pitch", "yaw", "roll"}, F32);
    if (t == "Transform")
        return {sub(1, "rotation", "CySkalyr.Quat"), sub(2, "translation", "CySkalyr.Vec3"),
                sub(3, "scale", "CySkalyr.Vec3")};
    if (t == "DTransform")
        return {sub(1, "rotation", "CySkalyr.DQuat"), sub(2, "translation", "CySkalyr.DVec3"),
                sub(3, "scale", "CySkalyr.DVec3")};
    if (t == "RigidTransform") return {sub(1, "rotation", "CySkalyr.Quat"), sub(2, "translation", "CySkalyr.Vec3")};
    if (t == "DRigidTransform")
        return {sub(1, "rotation", "CySkalyr.DQuat"), sub(2, "translation", "CySkalyr.DVec3")};
    if (t == "WorldRigidTransform")
        return {sub(1, "rotation", "CySkalyr.Quat"), sub(2, "translation", "CySkalyr.DVec3")};
    if (t == "Mat3") return {sub(1, "c0", "CySkalyr.Vec3"), sub(2, "c1", "CySkalyr.Vec3"), sub(3, "c2", "CySkalyr.Vec3")};
    if (t == "DMat3")
        return {sub(1, "c0", "CySkalyr.DVec3"), sub(2, "c1", "CySkalyr.DVec3"), sub(3, "c2", "CySkalyr.DVec3")};
    if (t == "Mat4")
        return {sub(1, "c0", "CySkalyr.Vec4"), sub(2, "c1", "CySkalyr.Vec4"), sub(3, "c2", "CySkalyr.Vec4"),
                sub(4, "c3", "CySkalyr.Vec4")};
    if (t == "DMat4")
        return {sub(1, "c0", "CySkalyr.DVec4"), sub(2, "c1", "CySkalyr.DVec4"), sub(3, "c2", "CySkalyr.DVec4"),
                sub(4, "c3", "CySkalyr.DVec4")};
    if (t == "Mat3x4") return {sub(1, "r0", "CySkalyr.Vec4"), sub(2, "r1", "CySkalyr.Vec4"), sub(3, "r2", "CySkalyr.Vec4")};
    if (t == "DMat3x4")
        return {sub(1, "r0", "CySkalyr.DVec4"), sub(2, "r1", "CySkalyr.DVec4"), sub(3, "r2", "CySkalyr.DVec4")};
    if (t == "Aabb") return {sub(1, "lower", "CySkalyr.Vec3"), sub(2, "upper", "CySkalyr.Vec3")};
    if (t == "DAabb") return {sub(1, "lower", "CySkalyr.DVec3"), sub(2, "upper", "CySkalyr.DVec3")};
    if (t == "Sphere") return {sub(1, "center", "CySkalyr.Vec3"), one(2, "radius", F32)};
    if (t == "DSphere") return {sub(1, "center", "CySkalyr.DVec3"), one(2, "radius", F64)};
    if (t == "Plane") return {sub(1, "normal", "CySkalyr.Vec3"), one(2, "d", F32)};
    if (t == "DPlane") return {sub(1, "normal", "CySkalyr.DVec3"), one(2, "d", F64)};
    if (t == "Ray") return {sub(1, "origin", "CySkalyr.Vec3"), sub(2, "direction", "CySkalyr.Vec3")};
    if (t == "DRay") return {sub(1, "origin", "CySkalyr.DVec3"), sub(2, "direction", "CySkalyr.DVec3")};
    if (t == "Segment") return {sub(1, "a", "CySkalyr.Vec3"), sub(2, "b", "CySkalyr.Vec3")};
    if (t == "DSegment") return {sub(1, "a", "CySkalyr.DVec3"), sub(2, "b", "CySkalyr.DVec3")};
    if (t == "Capsule") return {sub(1, "a", "CySkalyr.Vec3"), sub(2, "b", "CySkalyr.Vec3"), one(3, "radius", F32)};
    if (t == "DCapsule") return {sub(1, "a", "CySkalyr.DVec3"), sub(2, "b", "CySkalyr.DVec3"), one(3, "radius", F64)};
    if (t == "Obb")
        return {sub(1, "rotation", "CySkalyr.Quat"), sub(2, "center", "CySkalyr.Vec3"),
                sub(3, "halfExtents", "CySkalyr.Vec3")};
    if (t == "DObb")
        return {sub(1, "rotation", "CySkalyr.DQuat"), sub(2, "center", "CySkalyr.DVec3"),
                sub(3, "halfExtents", "CySkalyr.DVec3")};
    if (t == "Triangle") return {sub(1, "a", "CySkalyr.Vec3"), sub(2, "b", "CySkalyr.Vec3"), sub(3, "c", "CySkalyr.Vec3")};
    if (t == "DTriangle")
        return {sub(1, "a", "CySkalyr.DVec3"), sub(2, "b", "CySkalyr.DVec3"), sub(3, "c", "CySkalyr.DVec3")};
    if (t == "Color") return scalars({"r", "g", "b", "a"}, F32);
    if (t == "Color8") return scalars({"r", "g", "b", "a"}, VU);
    if (t == "Hsv") return scalars({"hue", "saturation", "value"}, F32);
    return {};
}

void testFieldTables(test::TestContext& ctx) {
    forEachType<AllCySkalyrTypes>([&]<typename T>() {
        const std::vector<FieldRow> expected = expectedTable(TypeSchema<T>::kTypeName);
        CHECK_TYPE(T, !expected.empty() && fieldTable<T>() == expected);
    });
}

void testFieldDefaults(test::TestContext& ctx) {
    forEachType<AllCySkalyrTypes>([&]<typename T>() {
        CHECK_TYPE(T, defaultsMatchDefaultConstructed<T>());
        // Writers never omit a field equal to its default: an all-default object writes every field.
        const auto bytes = BinaryWriter::writeDocument(T{});
        HandEncoderProbe probe;
        CHECK_TYPE(T, bytes && probe.fieldCountOfRootStruct(bytes.value()) == fieldTable<T>().size());
    });
}

// Bit-exact round trips of every type, for T{} (every field equal to its default; Aabb{} is the
// empty box, made of infinities) and for the 20 samples that put every special value (-0.0,
// infinities, NaNs with and without payload, denormals, extremes) in every scalar slot.
void testRoundTripsAllTypes(test::TestContext& ctx) {
    forEachType<AllCySkalyrTypes>([&]<typename T>() {
        bool exactNonDeterministic = true;
        bool exactDeterministic = true;
        bool exactJson = true;
        bool matchesSpecification = true;
        for (size_t k = 0; k <= kSampleCount; ++k) {
            const T value = k == kSampleCount ? T{} : sample<T>(k);
            const std::vector<Leaf> exact = leaves(value);
            const std::vector<Leaf> canonical = canonicalNaN(exact);
            // Non-deterministic binary keeps every bit, NaN sign and payload included.
            const auto nd = binaryRoundTrip(value, false);
            exactNonDeterministic = exactNonDeterministic && nd && leaves(*nd) == exact;
            // Deterministic binary (the default) and JSON keep every bit, except that a NaN comes
            // back as the canonical quiet NaN (0x7FC00000 / 0x7FF8000000000000).
            const auto d = binaryRoundTrip(value, true);
            exactDeterministic = exactDeterministic && d && leaves(*d) == canonical;
            const auto j = jsonRoundTrip(value);
            exactJson = exactJson && j && leaves(*j) == canonical;
            // The writer produces what the specification says, byte for byte.
            const auto doc = BinaryWriter::writeDocument(value);
            matchesSpecification = matchesSpecification && doc && doc.value() == specDocument(value);
        }
        CHECK_TYPE(T, exactNonDeterministic);
        CHECK_TYPE(T, exactDeterministic);
        CHECK_TYPE(T, exactJson);
        CHECK_TYPE(T, matchesSpecification);
    });
}

// Reading a document where one field is missing: that member takes the value of T{}, the others
// the values of the file, even when reading into an object that already holds other values.
void testMissingFieldAllTypes(test::TestContext& ctx) {
    forEachType<AllCySkalyrTypes>([&]<typename T>() {
        const T inFile = sample<T>(3);
        const T before = sample<T>(5);
        const T defaults{};
        const auto table = fieldTable<T>();
        const auto fileFields = fieldLeaves(inFile);
        const auto defaultFields = fieldLeaves(defaults);

        WriteOptions exact;
        exact.deterministic = false;
        const auto bytes = BinaryWriter::writeDocument(inFile, exact);
        JsonWriteOptions compact;
        compact.pretty = false;
        const auto json = JsonWriter::writeToString(inFile, compact);
        CHECK_TYPE(T, bytes && json);
        if (!bytes || !json) return;

        bool binaryOk = true;
        bool jsonOk = true;
        for (size_t missing = 0; missing < table.size(); ++missing) {
            const auto reduced = withoutRootField(bytes.value(), missing);
            T fromBinary = before;
            const bool readBinary = reduced && BinaryReader::readDocument(reduced.value(), fromBinary).isOk();
            const auto gotBinary = fieldLeaves(fromBinary);

            const auto reducedJson = withoutJsonKey(json.value(), table[missing].name);
            T fromJson = before;
            const bool readJson = reducedJson && reducedJson.value() != json.value() &&
                                  JsonReader::readFromString(reducedJson.value(), fromJson).isOk();
            const auto gotJson = fieldLeaves(fromJson);

            binaryOk = binaryOk && readBinary && reduced->size() < bytes.value().size();
            jsonOk = jsonOk && readJson;
            for (size_t f = 0; f < table.size(); ++f) {
                const std::vector<Leaf>& want = f == missing ? defaultFields[f] : fileFields[f];
                binaryOk = binaryOk && gotBinary[f] == want;
                jsonOk = jsonOk && canonicalNaN(gotJson[f]) == canonicalNaN(want);
            }
        }
        CHECK_TYPE(T, binaryOk);
        CHECK_TYPE(T, jsonOk);
    });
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

// ---- Lot 1: the special values, one by one ------------------------------------------------------
// The same guarantees as testRoundTripsAllTypes, spelled out for the cases the format must keep:
// -0.0, infinities, a NaN, a denormal, the empty box Aabb{} and a value equal to its field default.
template <typename T>
void checkExactRoundTrips(test::TestContext& ctx, const T& value) {
    const std::vector<Leaf> exact = leaves(value);
    const auto nd = binaryRoundTrip(value, false);
    CHECK_TYPE(T, nd && leaves(*nd) == exact);
    const auto d = binaryRoundTrip(value, true);
    CHECK_TYPE(T, d && leaves(*d) == canonicalNaN(exact));
    const auto j = jsonRoundTrip(value);
    CHECK_TYPE(T, j && leaves(*j) == canonicalNaN(exact));
}

void testSpecialValues(test::TestContext& ctx) {
    using LF = std::numeric_limits<float>;
    using LD = std::numeric_limits<double>;
    const float nanWithPayload = std::bit_cast<float>(0x7FC01234U);
    // -0.0 and infinities.
    checkExactRoundTrips(ctx, cyskalyr::Vec3{-0.0f, LF::infinity(), -LF::infinity()});
    checkExactRoundTrips(ctx, cyskalyr::DVec2{-0.0, -LD::infinity()});
    checkExactRoundTrips(ctx, cyskalyr::Plane{cyskalyr::Vec3{-0.0f, -0.0f, -1.0f}, -0.0f});
    // A NaN: exact (payload included) in non-deterministic binary, canonical otherwise.
    checkExactRoundTrips(ctx, cyskalyr::Quat{nanWithPayload, 0.0f, 0.0f, 1.0f});
    checkExactRoundTrips(ctx, cyskalyr::Color{LF::quiet_NaN(), 0.5f, -0.0f, 1.0f});
    {
        const auto d = binaryRoundTrip(cyskalyr::Quat{nanWithPayload, 0.0f, 0.0f, 1.0f}, true);
        CYKIVE_CHECK(ctx, d && std::bit_cast<uint32_t>(d->x) == kCanonicalNaN32Bits);
        const auto nd = binaryRoundTrip(cyskalyr::Quat{nanWithPayload, 0.0f, 0.0f, 1.0f}, false);
        CYKIVE_CHECK(ctx, nd && std::bit_cast<uint32_t>(nd->x) == 0x7FC01234U);
    }
    // Denormals.
    checkExactRoundTrips(ctx, cyskalyr::Vec2{LF::denorm_min(), -std::bit_cast<float>(0x00400000U)});
    checkExactRoundTrips(ctx, cyskalyr::DSphere{cyskalyr::DVec3{LD::denorm_min(), 0.0, 0.0}, -LD::denorm_min()});
    // The empty box: +inf lower, -inf upper.
    checkExactRoundTrips(ctx, cyskalyr::Aabb{});
    checkExactRoundTrips(ctx, cyskalyr::DAabb{});
    {
        const auto back = jsonRoundTrip(cyskalyr::Aabb{});
        CYKIVE_CHECK(ctx, back && back->isEmpty() && back->lower.x == LF::infinity() &&
                              back->upper.z == -LF::infinity());
    }
    // A value equal to its field default (identity rotation, unit scale, alpha 255).
    cyskalyr::Transform t;
    t.translation = cyskalyr::Vec3{1.0f, 2.0f, 3.0f};
    checkExactRoundTrips(ctx, t);
    checkExactRoundTrips(ctx, cyskalyr::Color8{10, 20, 30, 255});
    checkExactRoundTrips(ctx, cyskalyr::WorldRigidTransform{});
}

// ---- Lot 1 inside other structures -------------------------------------------------------------
struct Scene {
    cyskalyr::Transform root;
    cyskalyr::WorldRigidTransform body;
    std::vector<cyskalyr::Aabb> bounds;
    std::optional<cyskalyr::Mat4> projection;
    cyskalyr::Color8 tint;
    cyskalyr::DSphere range;
    cyskalyr::Rotator view;
};
} // namespace

namespace cykive {
template <>
struct TypeSchema<Scene> {
    static constexpr std::string_view kTypeName = "test.cyskalyr.Scene";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("root", &Scene::root);
        s.template field<2>("body", &Scene::body);
        s.template field<3>("bounds", &Scene::bounds);
        s.template field<4>("projection", &Scene::projection);
        s.template field<5>("tint", &Scene::tint);
        s.template field<6>("range", &Scene::range);
        s.template field<7>("view", &Scene::view);
    }
};
} // namespace cykive

#if CYKIVE_CYSKALYR_HAS_VEC3A
namespace {
struct SolverBody { // the 16-byte storage of a solver, as linear/Vec3A.h shows it
    cyskalyr::Vec3A linear;
    cyskalyr::Vec3A angular;
};
} // namespace

namespace cykive {
template <>
struct TypeSchema<SolverBody> {
    static constexpr std::string_view kTypeName = "test.cyskalyr.SolverBody";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("linear", &SolverBody::linear);
        s.template field<2>("angular", &SolverBody::angular);
    }
};
} // namespace cykive
#endif

namespace {

bool sameScene(const Scene& a, const Scene& b) {
    return a.root == b.root && a.body == b.body && a.bounds == b.bounds && a.projection == b.projection &&
           a.tint == b.tint && a.range == b.range && a.view == b.view;
}

void testLot1NestedUse(test::TestContext& ctx) {
    Scene s;
    s.root = cyskalyr::Transform{cyskalyr::Vec3{10.0f, -20.0f, 30.5f}, cyskalyr::Quat{0.0f, 0.0f, 0.6f, 0.8f},
                                 cyskalyr::Vec3{2.0f, 2.0f, 2.0f}};
    s.body = cyskalyr::WorldRigidTransform{cyskalyr::DVec3{4.0e12, -1.5e11, 250.0}, cyskalyr::Quat{}};
    s.bounds = {cyskalyr::Aabb{}, cyskalyr::Aabb{cyskalyr::Vec3{-1.0f, -1.0f, -1.0f}, cyskalyr::Vec3{1.0f, 1.0f, 1.0f}}};
    cyskalyr::Mat4 m;
    m.c3 = cyskalyr::Vec4{5.0f, 6.0f, 7.0f, 1.0f};
    s.projection = m;
    s.tint = cyskalyr::Color8{255, 128, 0, 200};
    s.range = cyskalyr::DSphere{cyskalyr::DVec3{1.0e9, 0.0, -1.0e9}, 6.371e8};
    s.view = cyskalyr::Rotator::fromDegrees(-10.0f, 90.0f, 0.0f);

    auto bin = binaryRoundTrip(s, true);
    CYKIVE_CHECK(ctx, bin && sameScene(*bin, s));
    auto json = jsonRoundTrip(s);
    CYKIVE_CHECK(ctx, json && sameScene(*json, s));

    Scene moved = s;
    moved.root.translation.x += 1.0f;
    moved.body.translation.z = -250.0;
    moved.bounds[0] = cyskalyr::Aabb{cyskalyr::Vec3{0.0f, 0.0f, 0.0f}, cyskalyr::Vec3{0.0f, 0.0f, 0.0f}};
    moved.tint.a = 255;
    auto delta = DeltaCodec::encodeDelta(s, moved);
    CYKIVE_CHECK(ctx, delta.isOk());
    Scene replica = s;
    CYKIVE_CHECK(ctx, delta && DeltaCodec::applyDeltaBytes(replica, delta.value()).isOk());
    CYKIVE_CHECK(ctx, sameScene(replica, moved));
}

// ---- Lot 1 frozen documents ----------------------------------------------------------------------
// The document of sample<T>(1) for every type, deterministic with checksum: its size and XXH64
// must never change. Generated once with CYKIVE_DUMP_GOLDEN=1 and cross-checked against the
// independent encoder (testRoundTripsAllTypes).
struct FrozenDigest {
    std::string_view type;
    size_t size;
    uint64_t xxh;
};
// clang-format off
constexpr FrozenDigest kFrozenDigests[] = {
    {"CySkalyr.DVec3", 76, 0x8704712fbc9e3292ULL},
    {"CySkalyr.DQuat", 87, 0x0485cab89fe59d4eULL},
    {"CySkalyr.SectorCoord", 64, 0xea34cb6804d997b0ULL},
    {"CySkalyr.Vec2", 57, 0x687a9cf4db61dd3eULL},
    {"CySkalyr.DVec2", 65, 0x88b7dc1a32255fe7ULL},
    {"CySkalyr.IVec2", 55, 0x32778dc2fc789d39ULL},
    {"CySkalyr.Vec3", 64, 0xdb3f14863619bdc8ULL},
    {"CySkalyr.IVec3", 59, 0x7cd02e77eb244e12ULL},
    {"CySkalyr.Vec4", 71, 0xe131a75201136585ULL},
    {"CySkalyr.DVec4", 87, 0xa06b599769aed845ULL},
    {"CySkalyr.IVec4", 67, 0x0b6b28908ccb665fULL},
    {"CySkalyr.Quat", 71, 0xcefa86eb9ff3a848ULL},
    {"CySkalyr.Rotator", 64, 0xd14c77150db53ef0ULL},
    {"CySkalyr.Transform", 131, 0x41e9caf3f717b16bULL},
    {"CySkalyr.DTransform", 172, 0x37f2cae8203f8000ULL},
    {"CySkalyr.RigidTransform", 104, 0x4c99e691c995e57dULL},
    {"CySkalyr.DRigidTransform", 132, 0xa607fa770fbe6a7cULL},
    {"CySkalyr.WorldRigidTransform", 116, 0xa826d5050a6ab51fULL},
    {"CySkalyr.Mat3", 124, 0x05fc67ec969adecbULL},
    {"CySkalyr.DMat3", 160, 0xcea3dfa12ad4610bULL},
    {"CySkalyr.Mat4", 180, 0x2545a2c06cd26f41ULL},
    {"CySkalyr.DMat4", 244, 0x6b27afc4a8ea1325ULL},
    {"CySkalyr.Mat3x4", 145, 0x3f75bf2ae856734eULL},
    {"CySkalyr.DMat3x4", 194, 0xd5adf7654fae0ea1ULL},
    {"CySkalyr.Aabb", 97, 0xfdd46b44ee7ba91dULL},
    {"CySkalyr.DAabb", 121, 0xe2f86b26c0ec76dfULL},
    {"CySkalyr.Sphere", 77, 0xebf64ec79c25c06cULL},
    {"CySkalyr.DSphere", 93, 0xee71f9b08053a9f8ULL},
    {"CySkalyr.Plane", 77, 0x27d6725b507dd49eULL},
    {"CySkalyr.DPlane", 93, 0xeaac0e5a8a87d63bULL},
    {"CySkalyr.Ray", 97, 0x5da9e99942c42273ULL},
    {"CySkalyr.DRay", 121, 0x89aa17b763213129ULL},
    {"CySkalyr.Segment", 97, 0x28e5f5cc8ff072f8ULL},
    {"CySkalyr.DSegment", 121, 0xd1e84a7434d0e018ULL},
    {"CySkalyr.Capsule", 104, 0xb1c7c0cb9fddda0dULL},
    {"CySkalyr.DCapsule", 132, 0xb27f402402a1681bULL},
    {"CySkalyr.Obb", 131, 0xb90db690c6d8a093ULL},
    {"CySkalyr.DObb", 172, 0x46219ee35eef52f9ULL},
    {"CySkalyr.Triangle", 124, 0x967c6c9641f2766cULL},
    {"CySkalyr.DTriangle", 160, 0x9025040e061ac01dULL},
    {"CySkalyr.Color", 71, 0x5befcf19cdfddfe6ULL},
    {"CySkalyr.Color8", 61, 0x5dff94d31e58391dULL},
    {"CySkalyr.Hsv", 64, 0x5b19b4fbc035bc1dULL},
#if CYKIVE_CYSKALYR_HAS_VEC3A
    {"CySkalyr.Vec3A", 64, 0x805b7a99b986e83aULL},
#endif
};
// clang-format on

// Whole documents of three lot 1 types, readable by hand.
// clang-format off
const uint8_t kGoldenTransform[] = { // Transform{translation (100, -0, +inf), rotation (0, 0, 0.6, 0.8), scale 1}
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
const uint8_t kGoldenWorldRigid[] = { // WorldRigidTransform{translation (4e12, -1.5e11, 250), identity}
    0x43, 0x59, 0x4b, 0x49, 0x56, 0x45, 0x00, 0x01, 0x0c, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x60, 0xc0, 0x95, 0x8c, 0x92, 0x76, 0x93, 0x4f, 0x4c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x4e, 0x7f, 0xd0, 0x9e, 0xef, 0xf7, 0x04, 0xe6, 0x4b, 0x01, 0x02, 0x01, 0x00, 0x05, 0x1e, 0x01,
    0x04, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x02, 0x00, 0x00, 0x80, 0x3f, 0x02, 0x00, 0x05,
    0x23, 0x01, 0x03, 0x01, 0x00, 0x03, 0x00, 0x00, 0x00, 0xa2, 0x94, 0x1a, 0x8d, 0x42, 0x02, 0x00,
    0x03, 0x00, 0x00, 0x00, 0x2e, 0x59, 0x76, 0x41, 0xc2, 0x03, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x40, 0x6f, 0x40,
};
const uint8_t kGoldenColor8[] = { // Color8{255, 128, 0, 255}
    0x43, 0x59, 0x4b, 0x49, 0x56, 0x45, 0x00, 0x01, 0x0c, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0xf4, 0xba, 0x67, 0xbd, 0x5b, 0x0f, 0xca, 0x19, 0x16, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x26, 0x4b, 0xf2, 0x7f, 0x2e, 0xa8, 0x84, 0x59, 0x15, 0x01, 0x04, 0x01, 0x00, 0x00, 0xff, 0x01,
    0x02, 0x00, 0x00, 0x80, 0x01, 0x03, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0xff, 0x01,
};
// clang-format on
const std::string_view kGoldenTransformJson =
    R"({"__type":"CySkalyr.Transform","__version":1,"rotation":{"__type":"CySkalyr.Quat","__version":1,"w":0.800000011920929,"x":0.0,"y":0.0,"z":0.6000000238418579},"scale":{"__type":"CySkalyr.Vec3","__version":1,"x":1.0,"y":1.0,"z":1.0},"translation":{"__type":"CySkalyr.Vec3","__version":1,"x":100.0,"y":-0.0,"z":{"__float":"Infinity"}}})";

template <typename T>
std::optional<FrozenDigest> digestOf() {
    const auto doc = BinaryWriter::writeDocument(sample<T>(1));
    if (!doc) return std::nullopt;
    return FrozenDigest{TypeSchema<T>::kTypeName, doc.value().size(), xxh64(doc.value().data(), doc.value().size(), 0ULL)};
}

void testLot1FrozenBytes(test::TestContext& ctx) {
    const bool dump = dumpRequested();
    if (dump) std::printf("constexpr FrozenDigest kFrozenDigests[] = {\n");
    size_t index = 0;
    forEachType<AllCySkalyrTypes>([&]<typename T>() {
        const auto d = digestOf<T>();
        if (dump && d) std::printf("    {\"%s\", %zu, 0x%016llxULL},\n", std::string(d->type).c_str(), d->size,
                                   static_cast<unsigned long long>(d->xxh));
        const bool frozen = d && index < std::size(kFrozenDigests) && kFrozenDigests[index].type == d->type &&
                            kFrozenDigests[index].size == d->size && kFrozenDigests[index].xxh == d->xxh;
        CHECK_TYPE(T, frozen);
        ++index;
    });
    if (dump) std::printf("};\n");

    const cyskalyr::Transform t{cyskalyr::Vec3{100.0f, -0.0f, std::numeric_limits<float>::infinity()},
                                cyskalyr::Quat{0.0f, 0.0f, 0.6f, 0.8f}};
    const cyskalyr::WorldRigidTransform w{cyskalyr::DVec3{4.0e12, -1.5e11, 250.0}, cyskalyr::Quat{}};
    const cyskalyr::Color8 c{255, 128, 0, 255};
    const auto wt = BinaryWriter::writeDocument(t).value();
    const auto ww = BinaryWriter::writeDocument(w).value();
    const auto wc = BinaryWriter::writeDocument(c).value();
    dumpIfRequested("kGoldenTransform", wt);
    dumpIfRequested("kGoldenWorldRigid", ww);
    dumpIfRequested("kGoldenColor8", wc);
    CYKIVE_CHECK(ctx, wt == specDocument(t) && ww == specDocument(w) && wc == specDocument(c));
    CYKIVE_CHECK(ctx, equalsArray(wt, kGoldenTransform, sizeof(kGoldenTransform)));
    CYKIVE_CHECK(ctx, equalsArray(ww, kGoldenWorldRigid, sizeof(kGoldenWorldRigid)));
    CYKIVE_CHECK(ctx, equalsArray(wc, kGoldenColor8, sizeof(kGoldenColor8)));
    auto rt = BinaryReader::readDocument<cyskalyr::Transform>(
        std::span<const uint8_t>(kGoldenTransform, sizeof(kGoldenTransform)));
    CYKIVE_CHECK(ctx, rt && leaves(rt.value()) == leaves(t));

    JsonWriteOptions compact;
    compact.pretty = false;
    const auto json = JsonWriter::writeToString(t, compact);
    if (dump && json) std::printf("%s\n", json.value().c_str());
    CYKIVE_CHECK(ctx, json && json.value() == kGoldenTransformJson);
}

// ---- Lot 2: Vec3A ------------------------------------------------------------------------------
#if CYKIVE_CYSKALYR_HAS_VEC3A
const std::string_view kGoldenVec3AJson =
    R"({"__type":"CySkalyr.Vec3A","__version":1,"x":1.5,"y":-0.0,"z":{"__float":"Infinity"}})";

// Vec3A is written as a Vec3 under its own name: the same payload, another type id in the header.
// Its padding is never written, and reading gives the padding of Vec3A{}.
void testLot2Vec3A(test::TestContext& ctx) {
    using cyskalyr::Vec3;
    using cyskalyr::Vec3A;
    const float inf = std::numeric_limits<float>::infinity();
    Vec3A a{1.5f, -0.0f, inf};
    const auto clean = BinaryWriter::writeDocument(a);
    a.padding = 7.0f; // what arithmetic may leave there
    const auto dirty = BinaryWriter::writeDocument(a);
    const auto asVec3 = BinaryWriter::writeDocument(Vec3{1.5f, -0.0f, inf});
    CYKIVE_CHECK(ctx, clean && dirty && asVec3);
    if (!clean || !dirty || !asVec3) return;
    CYKIVE_CHECK(ctx, clean.value() == dirty.value());
    CYKIVE_CHECK(ctx, clean.value().size() == asVec3.value().size() &&
                          std::equal(clean.value().begin() + kFileHeaderSize, clean.value().end(),
                                     asVec3.value().begin() + kFileHeaderSize));
    FileHeader header;
    CYKIVE_CHECK(ctx, decodeFileHeader(clean.value(), header) &&
                          header.rootTypeId == typeIdFromName("CySkalyr.Vec3A") &&
                          header.rootTypeId != typeIdFromName("CySkalyr.Vec3"));

    const auto back = BinaryReader::readDocument<Vec3A>(dirty.value());
    CYKIVE_CHECK(ctx, back && back.value() == a && std::bit_cast<uint32_t>(back.value().y) == 0x80000000U &&
                          back.value().padding == 0.0f && back.value().xyz() == Vec3(1.5f, -0.0f, inf));

    JsonWriteOptions compact;
    compact.pretty = false;
    const auto json = JsonWriter::writeToString(a, compact);
    if (dumpRequested() && json) std::printf("%s\n", json.value().c_str());
    CYKIVE_CHECK(ctx, json && json.value() == kGoldenVec3AJson);
    const auto fromJson = JsonReader::readFromString<Vec3A>(kGoldenVec3AJson);
    CYKIVE_CHECK(ctx, fromJson && fromJson.value() == a && fromJson.value().padding == 0.0f);

    // A Vec3A member of an application struct is a nested CySkalyr.Vec3A, deltas included.
    SolverBody body;
    body.linear = Vec3A{1.0f, -2.0f, 3.0f};
    body.angular = Vec3A{0.0f, 0.25f, -0.0f};
    body.angular.padding = -1.0f;
    const auto bodyBack = binaryRoundTrip(body, true);
    CYKIVE_CHECK(ctx, bodyBack && bodyBack->linear == body.linear && bodyBack->angular == body.angular);
    const auto bodyJson = jsonRoundTrip(body);
    CYKIVE_CHECK(ctx, bodyJson && bodyJson->linear == body.linear && bodyJson->angular == body.angular);
    SolverBody moved = body;
    moved.linear.y = 5.0f;
    moved.angular.padding = 9.0f; // not a component: no delta for it
    const auto delta = DeltaCodec::encodeDelta(body, moved);
    SolverBody replica = body;
    CYKIVE_CHECK(ctx, delta && DeltaCodec::applyDeltaBytes(replica, delta.value()).isOk());
    CYKIVE_CHECK(ctx, replica.linear == moved.linear && replica.angular == moved.angular &&
                          replica.angular.padding == body.angular.padding);
}
#endif

} // namespace

int main() {
    test::TestContext ctx;
    testFieldTables(ctx);
    testFieldDefaults(ctx);
    testRoundTripsAllTypes(ctx);
    testMissingFieldAllTypes(ctx);
    testSpecialValues(ctx);
    testDoubleRoundTrips(ctx);
    testSectorRoundTrips(ctx);
    testNestedUse(ctx);
    testLot1NestedUse(ctx);
    testSchemaEvolution(ctx);
    testFrozenBytes(ctx);
    testLot1FrozenBytes(ctx);
#if CYKIVE_CYSKALYR_HAS_VEC3A
    testLot2Vec3A(ctx);
#endif
    return ctx.summary("CySkalyrAdapters");
}
