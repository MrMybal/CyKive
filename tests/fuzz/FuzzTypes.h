// Shared document type for the CyKive fuzzers: covers every supported field category.
#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "cykive/CyKive.h"

namespace fz {

// Bitwise equality, except that any two NaNs compare equal (deterministic encoding
// canonicalizes NaN payloads, so a mutated NaN legitimately changes bits on re-encode).
template <typename F>
[[nodiscard]] bool sameFloat(F a, F b) {
    if (a != a && b != b) return true;
    return std::memcmp(&a, &b, sizeof(F)) == 0;
}

enum class Kind : uint8_t { A = 0, B = 1, C = 7 };

struct Leaf {
    int32_t a = 0;
    double b = 0.0;
    std::string tag;
    bool operator==(const Leaf& o) const {
        return a == o.a && sameFloat(b, o.b) && tag == o.tag;
    }
};

struct Doc {
    uint64_t id = 0;
    int8_t small = 0;
    std::string title;
    std::vector<float> weights;
    std::vector<Leaf> leaves;
    std::map<std::string, int64_t> counters;
    std::optional<Leaf> extra;
    std::vector<uint8_t> blob;
    std::variant<std::monostate, int32_t, std::string, Leaf> var;
    std::unique_ptr<Leaf> ptr;
    std::vector<std::vector<int16_t>> nested;
    std::array<uint32_t, 3> arr{};
    Kind kind = Kind::A;
    std::optional<std::optional<int32_t>> oo;
    std::map<int32_t, std::vector<std::string>> mv;
};

} // namespace fz

namespace cykive {
template <>
struct EnumSchema<fz::Kind> {
    static constexpr std::string_view kTypeName = "fz.Kind";
    static std::vector<EnumEntry> entries() { return {{"A", 0}, {"B", 1}, {"C", 7}}; }
};
template <>
struct TypeSchema<fz::Leaf> {
    static constexpr std::string_view kTypeName = "fz.Leaf";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        s.template field<1>("a", &fz::Leaf::a);
        s.template field<2>("b", &fz::Leaf::b);
        s.template field<3>("tag", &fz::Leaf::tag);
    }
};
template <>
struct TypeSchema<fz::Doc> {
    static constexpr std::string_view kTypeName = "fz.Doc";
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        using D = fz::Doc;
        s.template field<1>("id", &D::id);
        s.template field<2>("small", &D::small);
        s.template field<3>("title", &D::title);
        s.template field<4>("weights", &D::weights);
        s.template field<5>("leaves", &D::leaves);
        s.template field<6>("counters", &D::counters);
        s.template field<7>("extra", &D::extra);
        s.template field<8>("blob", &D::blob);
        s.template field<9>("var", &D::var);
        s.template field<10>("ptr", &D::ptr);
        s.template field<11>("nested", &D::nested);
        s.template field<12>("arr", &D::arr);
        s.template field<13>("kind", &D::kind);
        s.template field<14>("oo", &D::oo);
        s.template field<15>("mv", &D::mv);
    }
};
} // namespace cykive

