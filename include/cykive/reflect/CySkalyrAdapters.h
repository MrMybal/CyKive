#pragma once

// Canonical CyKive schemas for the maths types of CySkalyr (cyskalyr::).
//
// THIS HEADER IS THE ONLY PLACE ALLOWED TO SPECIALIZE cykive::TypeSchema FOR A cyskalyr:: TYPE.
// Every Cyngine library includes it instead of writing its own specialization: two definitions
// of the same specialization violate the one-definition rule, and two different field layouts
// make files written by one library unreadable by another.
//
// Enabled with the CMake option CYKIVE_WITH_CYSKALYR=ON; link CyKive::CySkalyr (which brings
// CySkalyr::CySkalyr). Not included by cykive/CyKive.h. Templates and inline code only: nothing
// to link besides CySkalyr itself.
//
// Format rules (permanent once a file is written; see docs/ConsumerHandoff.md):
//   - a type gets a schema only if CySkalyr pins its name with CY_STABLE_TYPE_NAME; the schema
//     name IS that stable name (kTypeName = cysokl::typeName<T>(), e.g. "CySkalyr.DVec3"), so
//     f32 and f64 twins have distinct names;
//   - field ids start at 1 in member order and are never reused; kVersion = 1;
//   - the default value of every field is the member of a default-constructed object (T{}); it
//     only applies when a field is absent while reading: writers always write every field;
//   - values are stored as they are, at full precision: no quantization, no unit or frame
//     conversion. CySkalyr's conventions (centimetres, +X forward, +Y right, +Z up,
//     left-handed) are NOT encoded in the file.

#include <cysokl/types/TypeId.h>
#include <cyskalyr/linear/Quat.h>
#include <cyskalyr/linear/Vec3.h>
#include <cyskalyr/lwc/Sectors.h>

#include <string_view>

#include "cykive/reflect/Schema.h"

namespace cykive {

// ---- Lot 0 ---------------------------------------------------------------------------------

// "CySkalyr.DVec3" = cyskalyr::TVec3<f64>: 1 x, 2 y, 3 z (f64, Fixed64).
template <>
struct TypeSchema<cyskalyr::DVec3> {
    static constexpr std::string_view kTypeName = cysokl::typeName<cyskalyr::DVec3>();
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        using T = cyskalyr::DVec3;
        constexpr T d{};
        s.template field<1>("x", &T::x).defaultValue(d.x);
        s.template field<2>("y", &T::y).defaultValue(d.y);
        s.template field<3>("z", &T::z).defaultValue(d.z);
    }
};

// "CySkalyr.DQuat" = cyskalyr::TQuat<f64>: 1 x, 2 y, 3 z, 4 w (f64, Fixed64). Defaults are the
// identity (w = 1).
template <>
struct TypeSchema<cyskalyr::DQuat> {
    static constexpr std::string_view kTypeName = cysokl::typeName<cyskalyr::DQuat>();
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        using T = cyskalyr::DQuat;
        constexpr T d{};
        s.template field<1>("x", &T::x).defaultValue(d.x);
        s.template field<2>("y", &T::y).defaultValue(d.y);
        s.template field<3>("z", &T::z).defaultValue(d.z);
        s.template field<4>("w", &T::w).defaultValue(d.w);
    }
};

// "CySkalyr.SectorCoord" = cyskalyr::SectorCoord: 1 x, 2 y, 3 z (i64, zigzag varint).
template <>
struct TypeSchema<cyskalyr::SectorCoord> {
    static constexpr std::string_view kTypeName = cysokl::typeName<cyskalyr::SectorCoord>();
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) {
        using T = cyskalyr::SectorCoord;
        constexpr T d{};
        s.template field<1>("x", &T::x).defaultValue(d.x);
        s.template field<2>("y", &T::y).defaultValue(d.y);
        s.template field<3>("z", &T::z).defaultValue(d.z);
    }
};

} // namespace cykive
