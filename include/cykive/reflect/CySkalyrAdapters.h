#pragma once

// Canonical CyKive schemas for the maths types of CySkalyr (cyskalyr::).
//
// THIS HEADER IS THE ONLY PLACE ALLOWED TO SPECIALIZE cykive::TypeSchema FOR A cyskalyr:: TYPE.
// Every Cyngine library includes it instead of writing its own specialization: two definitions
// of the same specialization violate the one-definition rule, and two different field layouts
// make files written by one library unreadable by another.
//
// Enabled with the CMake option CYKIVE_WITH_CYSKALYR=ON; link CyKive::CySkalyr (which brings
// CySkalyr::CySkalyr, 0.9 or later). Not included by cykive/CyKive.h. Templates and inline code
// only: nothing to link besides CySkalyr itself. The lot 2 schema (Vec3A) exists only with a
// CySkalyr that has the type (0.12 or later): CYKIVE_CYSKALYR_HAS_VEC3A is then 1, else 0.
//
// Format rules (permanent once a file is written; see docs/ConsumerHandoff.md):
//   - a type gets a schema only if CySkalyr pins its name with CY_STABLE_TYPE_NAME; the schema
//     name IS that stable name (kTypeName = cysokl::typeName<T>(), e.g. "CySkalyr.DVec3"), so
//     f32 and f64 twins have distinct names;
//   - field ids start at 1 in member order and are never reused; kVersion = 1;
//   - a member that is itself a CySkalyr type is a nested struct with its own canonical schema
//     (a Transform holds a "CySkalyr.Quat" and two "CySkalyr.Vec3"): no packed form;
//   - matrices are written in their memory layout, never transposed: Mat3 / Mat4 column by
//     column (c0, c1, ...), Mat3x4 row by row (r0, r1, r2; w is the translation);
//   - the default value of every field is the member of a default-constructed object (T{}); it
//     only applies when a field is absent while reading: writers always write every field;
//   - values are stored as they are, at full precision: no quantization, no unit or frame
//     conversion. CySkalyr's conventions (centimetres, +X forward, +Y right, +Z up,
//     left-handed, degrees in Rotator and Hsv) are NOT encoded in the file;
//   - invariants are NOT checked when reading (unit quaternion, unit ray direction or plane
//     normal, lower <= upper in a box...): reading assigns the members, it does not go through
//     the constructors and their debug checks. A valid value comes back bit for bit, but a
//     damaged or hand-edited file can produce an invalid one: validating is the caller's job.
//
// Guard: each schema checks at compile time that CySkalyr still pins the stable name and that
// the type has EXACTLY the described public data members, in this order and with these types.
// If CySkalyr changes a type, this header stops compiling instead of writing a wrong file.
//
// Schemas (name "CySkalyr.<Type>"; field id, name; scalars: f32 Fixed32, f64 Fixed64, i32/i64
// zigzag varint, u8 varint):
//   Vec2 / DVec2 / IVec2              1 x, 2 y                                  f32 / f64 / i32
//   Vec3 / DVec3 / IVec3              1 x, 2 y, 3 z                             f32 / f64 / i32
//   Vec4 / DVec4 / IVec4              1 x, 2 y, 3 z, 4 w                        f32 / f64 / i32
//   Quat / DQuat                      1 x, 2 y, 3 z, 4 w (identity: w = 1)      f32 / f64
//   Rotator                           1 pitch, 2 yaw, 3 roll (degrees)          f32
//   Transform / DTransform            1 rotation, 2 translation, 3 scale        Quat+Vec3 / DQuat+DVec3
//   RigidTransform / DRigidTransform  1 rotation, 2 translation                 Quat+Vec3 / DQuat+DVec3
//   WorldRigidTransform               1 rotation (Quat), 2 translation (DVec3)
//   Mat3 / DMat3                      1 c0, 2 c1, 3 c2 (columns)                Vec3 / DVec3
//   Mat4 / DMat4                      1 c0, 2 c1, 3 c2, 4 c3 (columns)          Vec4 / DVec4
//   Mat3x4 / DMat3x4                  1 r0, 2 r1, 3 r2 (rows)                   Vec4 / DVec4
//   Aabb / DAabb                      1 lower, 2 upper (empty: +inf / -inf)     Vec3 / DVec3
//   Sphere / DSphere                  1 center, 2 radius
//   Plane / DPlane                    1 normal, 2 d
//   Ray / DRay                        1 origin, 2 direction
//   Segment / DSegment                1 a, 2 b
//   Capsule / DCapsule                1 a, 2 b, 3 radius
//   Obb / DObb                        1 rotation, 2 center, 3 halfExtents
//   Triangle / DTriangle              1 a, 2 b, 3 c
//   Color / Color8                    1 r, 2 g, 3 b, 4 a (a = 1 / 255)          f32 / u8
//   Hsv                               1 hue, 2 saturation, 3 value              f32
//   SectorCoord                       1 x, 2 y, 3 z                             i64
//   Vec3A (lot 2, CySkalyr 0.12+)     1 x, 2 y, 3 z                             f32
// The f32 geometry types hold Vec3 / Quat / f32, their D twins DVec3 / DQuat / f64.
// Vec3A is written with the fields of Vec3 under its own name; its fourth float, `padding`, is not
// a component (CySkalyr never compares or hashes it): it is not written and reading leaves it as
// it is (0 in a value read as a new object, the padding of Vec3A{}).

#include <cysokl/types/TypeId.h>
#include <cyskalyr/extra/Color.h>
#include <cyskalyr/geom/Aabb.h>
#include <cyskalyr/geom/Obb.h>
#include <cyskalyr/geom/Plane.h>
#include <cyskalyr/geom/Ray.h>
#include <cyskalyr/geom/Sphere.h>
#include <cyskalyr/geom/Triangle.h>
#include <cyskalyr/linear/Mat3.h>
#include <cyskalyr/linear/Mat3x4.h>
#include <cyskalyr/linear/Mat4.h>
#include <cyskalyr/linear/Quat.h>
#include <cyskalyr/linear/RigidTransform.h>
#include <cyskalyr/linear/Rotator.h>
#include <cyskalyr/linear/Transform.h>
#include <cyskalyr/linear/Vec2.h>
#include <cyskalyr/linear/Vec3.h>
#include <cyskalyr/linear/Vec4.h>
#include <cyskalyr/lwc/Sectors.h>
#include <cyskalyr/lwc/WorldRigidTransform.h>
#if __has_include(<cyskalyr/linear/Vec3A.h>)
#include <cyskalyr/linear/Vec3A.h>
#define CYKIVE_CYSKALYR_HAS_VEC3A 1
#else
#define CYKIVE_CYSKALYR_HAS_VEC3A 0
#endif

#include <cstdint>
#include <string_view>
#include <type_traits>

#include "cykive/reflect/Schema.h"

namespace cykive {

namespace detail::cyskalyr_schema {

// One expected data member: its type and its pointer.
template <typename V, auto Ptr>
struct Member {
    using Value = V;
    static constexpr auto kPtr = Ptr;
};

// True when T has exactly the members Ms (count, order, types). The structured binding only
// compiles when every non-static data member of T is public and their count is the one given,
// so an added, removed or private member is a compile error; the addresses then check the order,
// and the member pointer types check the types.
template <typename T, typename... Ms>
consteval bool hasExactly() {
    static_assert(sizeof...(Ms) >= 2 && sizeof...(Ms) <= 4, "no CySkalyr schema type has this member count");
    if constexpr (!(std::is_same_v<std::remove_cv_t<decltype(Ms::kPtr)>, typename Ms::Value T::*> && ...)) {
        return false;
    } else {
        const T object{};
        const void* const expected[] = {static_cast<const void*>(&(object.*(Ms::kPtr)))...};
        if constexpr (sizeof...(Ms) == 2) {
            const auto& [m0, m1] = object;
            return expected[0] == &m0 && expected[1] == &m1;
        } else if constexpr (sizeof...(Ms) == 3) {
            const auto& [m0, m1, m2] = object;
            return expected[0] == &m0 && expected[1] == &m1 && expected[2] == &m2;
        } else {
            const auto& [m0, m1, m2, m3] = object;
            return expected[0] == &m0 && expected[1] == &m1 && expected[2] == &m2 && expected[3] == &m3;
        }
    }
}

// ---- Field lists, one per family: ids, names, member types ---------------------------------
// Each one gives kLayout<T> (the layout guard) and describe<T>(s) (ids from 1 in member order,
// defaults taken from T{}).

template <typename C> // Vec2 / DVec2 / IVec2
struct XyFields {
    template <typename T>
    static constexpr bool kLayout = hasExactly<T, Member<C, &T::x>, Member<C, &T::y>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("x", &T::x).defaultValue(d.x);
        s.template field<2>("y", &T::y).defaultValue(d.y);
    }
};

template <typename C> // Vec3 / DVec3 / IVec3 / SectorCoord
struct XyzFields {
    template <typename T>
    static constexpr bool kLayout = hasExactly<T, Member<C, &T::x>, Member<C, &T::y>, Member<C, &T::z>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("x", &T::x).defaultValue(d.x);
        s.template field<2>("y", &T::y).defaultValue(d.y);
        s.template field<3>("z", &T::z).defaultValue(d.z);
    }
};

template <typename C> // Vec4 / DVec4 / IVec4 / Quat / DQuat
struct XyzwFields {
    template <typename T>
    static constexpr bool kLayout =
        hasExactly<T, Member<C, &T::x>, Member<C, &T::y>, Member<C, &T::z>, Member<C, &T::w>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("x", &T::x).defaultValue(d.x);
        s.template field<2>("y", &T::y).defaultValue(d.y);
        s.template field<3>("z", &T::z).defaultValue(d.z);
        s.template field<4>("w", &T::w).defaultValue(d.w);
    }
};

// Vec3A: the fields of Vec3. The layout guard also names `padding`, the fourth member, which is
// never written (it belongs to no value, see linear/Vec3A.h).
struct Vec3AFields {
    template <typename T>
    static constexpr bool kLayout = hasExactly<T, Member<float, &T::x>, Member<float, &T::y>, Member<float, &T::z>,
                                               Member<float, &T::padding>>();
    template <typename T>
    static void describe(auto& s) {
        XyzFields<float>::template describe<T>(s);
    }
};

struct RotatorFields {
    template <typename T>
    static constexpr bool kLayout =
        hasExactly<T, Member<float, &T::pitch>, Member<float, &T::yaw>, Member<float, &T::roll>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("pitch", &T::pitch).defaultValue(d.pitch);
        s.template field<2>("yaw", &T::yaw).defaultValue(d.yaw);
        s.template field<3>("roll", &T::roll).defaultValue(d.roll);
    }
};

template <typename Q, typename V> // Transform / DTransform
struct TransformFields {
    template <typename T>
    static constexpr bool kLayout =
        hasExactly<T, Member<Q, &T::rotation>, Member<V, &T::translation>, Member<V, &T::scale>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("rotation", &T::rotation).defaultValue(d.rotation);
        s.template field<2>("translation", &T::translation).defaultValue(d.translation);
        s.template field<3>("scale", &T::scale).defaultValue(d.scale);
    }
};

template <typename Q, typename V> // RigidTransform / DRigidTransform / WorldRigidTransform
struct RigidFields {
    template <typename T>
    static constexpr bool kLayout = hasExactly<T, Member<Q, &T::rotation>, Member<V, &T::translation>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("rotation", &T::rotation).defaultValue(d.rotation);
        s.template field<2>("translation", &T::translation).defaultValue(d.translation);
    }
};

template <typename V> // Mat3 / DMat3 (columns)
struct Columns3Fields {
    template <typename T>
    static constexpr bool kLayout = hasExactly<T, Member<V, &T::c0>, Member<V, &T::c1>, Member<V, &T::c2>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("c0", &T::c0).defaultValue(d.c0);
        s.template field<2>("c1", &T::c1).defaultValue(d.c1);
        s.template field<3>("c2", &T::c2).defaultValue(d.c2);
    }
};

template <typename V> // Mat4 / DMat4 (columns)
struct Columns4Fields {
    template <typename T>
    static constexpr bool kLayout =
        hasExactly<T, Member<V, &T::c0>, Member<V, &T::c1>, Member<V, &T::c2>, Member<V, &T::c3>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("c0", &T::c0).defaultValue(d.c0);
        s.template field<2>("c1", &T::c1).defaultValue(d.c1);
        s.template field<3>("c2", &T::c2).defaultValue(d.c2);
        s.template field<4>("c3", &T::c3).defaultValue(d.c3);
    }
};

template <typename V> // Mat3x4 / DMat3x4 (rows)
struct Rows3Fields {
    template <typename T>
    static constexpr bool kLayout = hasExactly<T, Member<V, &T::r0>, Member<V, &T::r1>, Member<V, &T::r2>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("r0", &T::r0).defaultValue(d.r0);
        s.template field<2>("r1", &T::r1).defaultValue(d.r1);
        s.template field<3>("r2", &T::r2).defaultValue(d.r2);
    }
};

template <typename V> // Aabb / DAabb
struct AabbFields {
    template <typename T>
    static constexpr bool kLayout = hasExactly<T, Member<V, &T::lower>, Member<V, &T::upper>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("lower", &T::lower).defaultValue(d.lower);
        s.template field<2>("upper", &T::upper).defaultValue(d.upper);
    }
};

template <typename V, typename C> // Sphere / DSphere
struct SphereFields {
    template <typename T>
    static constexpr bool kLayout = hasExactly<T, Member<V, &T::center>, Member<C, &T::radius>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("center", &T::center).defaultValue(d.center);
        s.template field<2>("radius", &T::radius).defaultValue(d.radius);
    }
};

template <typename V, typename C> // Plane / DPlane
struct PlaneFields {
    template <typename T>
    static constexpr bool kLayout = hasExactly<T, Member<V, &T::normal>, Member<C, &T::d>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T def{};
        s.template field<1>("normal", &T::normal).defaultValue(def.normal);
        s.template field<2>("d", &T::d).defaultValue(def.d);
    }
};

template <typename V> // Ray / DRay
struct RayFields {
    template <typename T>
    static constexpr bool kLayout = hasExactly<T, Member<V, &T::origin>, Member<V, &T::direction>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("origin", &T::origin).defaultValue(d.origin);
        s.template field<2>("direction", &T::direction).defaultValue(d.direction);
    }
};

template <typename V> // Segment / DSegment
struct SegmentFields {
    template <typename T>
    static constexpr bool kLayout = hasExactly<T, Member<V, &T::a>, Member<V, &T::b>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("a", &T::a).defaultValue(d.a);
        s.template field<2>("b", &T::b).defaultValue(d.b);
    }
};

template <typename V, typename C> // Capsule / DCapsule
struct CapsuleFields {
    template <typename T>
    static constexpr bool kLayout = hasExactly<T, Member<V, &T::a>, Member<V, &T::b>, Member<C, &T::radius>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("a", &T::a).defaultValue(d.a);
        s.template field<2>("b", &T::b).defaultValue(d.b);
        s.template field<3>("radius", &T::radius).defaultValue(d.radius);
    }
};

template <typename Q, typename V> // Obb / DObb
struct ObbFields {
    template <typename T>
    static constexpr bool kLayout =
        hasExactly<T, Member<Q, &T::rotation>, Member<V, &T::center>, Member<V, &T::halfExtents>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("rotation", &T::rotation).defaultValue(d.rotation);
        s.template field<2>("center", &T::center).defaultValue(d.center);
        s.template field<3>("halfExtents", &T::halfExtents).defaultValue(d.halfExtents);
    }
};

template <typename V> // Triangle / DTriangle
struct TriangleFields {
    template <typename T>
    static constexpr bool kLayout = hasExactly<T, Member<V, &T::a>, Member<V, &T::b>, Member<V, &T::c>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("a", &T::a).defaultValue(d.a);
        s.template field<2>("b", &T::b).defaultValue(d.b);
        s.template field<3>("c", &T::c).defaultValue(d.c);
    }
};

template <typename C> // Color (f32) / Color8 (u8)
struct RgbaFields {
    template <typename T>
    static constexpr bool kLayout =
        hasExactly<T, Member<C, &T::r>, Member<C, &T::g>, Member<C, &T::b>, Member<C, &T::a>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("r", &T::r).defaultValue(d.r);
        s.template field<2>("g", &T::g).defaultValue(d.g);
        s.template field<3>("b", &T::b).defaultValue(d.b);
        s.template field<4>("a", &T::a).defaultValue(d.a);
    }
};

struct HsvFields {
    template <typename T>
    static constexpr bool kLayout =
        hasExactly<T, Member<float, &T::hue>, Member<float, &T::saturation>, Member<float, &T::value>>();
    template <typename T>
    static void describe(auto& s) {
        constexpr T d{};
        s.template field<1>("hue", &T::hue).defaultValue(d.hue);
        s.template field<2>("saturation", &T::saturation).defaultValue(d.saturation);
        s.template field<3>("value", &T::value).defaultValue(d.value);
    }
};

// The common part of every canonical schema: the stable name, version 1, the guards.
template <typename T, typename Fields>
struct Schema {
    static_assert(!cysokl::StableTypeName<T>::value.empty(),
                  "CyKive gives a schema only to the CySkalyr types whose name is pinned with CY_STABLE_TYPE_NAME");
    static_assert(Fields::template kLayout<T>,
                  "this CySkalyr type no longer has the members its CyKive schema describes (count, order or "
                  "types): its file format would change, update cykive/reflect/CySkalyrAdapters.h deliberately");

    static constexpr std::string_view kTypeName = cysokl::typeName<T>();
    static constexpr SchemaVersion kVersion = 1;
    static void describe(auto& s) { Fields::template describe<T>(s); }
};

} // namespace detail::cyskalyr_schema

#define CYKIVE_DETAIL_CYSKALYR_SCHEMA(Type, ...)                                                    \
    template <>                                                                                    \
    struct TypeSchema<cyskalyr::Type> : detail::cyskalyr_schema::Schema<cyskalyr::Type, __VA_ARGS__> {}

// ---- Lot 0 ---------------------------------------------------------------------------------
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DVec3, detail::cyskalyr_schema::XyzFields<double>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DQuat, detail::cyskalyr_schema::XyzwFields<double>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(SectorCoord, detail::cyskalyr_schema::XyzFields<std::int64_t>);

// ---- Lot 1: vectors, rotations, transforms ---------------------------------------------------
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Vec2, detail::cyskalyr_schema::XyFields<float>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DVec2, detail::cyskalyr_schema::XyFields<double>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(IVec2, detail::cyskalyr_schema::XyFields<std::int32_t>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Vec3, detail::cyskalyr_schema::XyzFields<float>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(IVec3, detail::cyskalyr_schema::XyzFields<std::int32_t>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Vec4, detail::cyskalyr_schema::XyzwFields<float>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DVec4, detail::cyskalyr_schema::XyzwFields<double>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(IVec4, detail::cyskalyr_schema::XyzwFields<std::int32_t>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Quat, detail::cyskalyr_schema::XyzwFields<float>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Rotator, detail::cyskalyr_schema::RotatorFields);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Transform, detail::cyskalyr_schema::TransformFields<cyskalyr::Quat, cyskalyr::Vec3>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DTransform,
                              detail::cyskalyr_schema::TransformFields<cyskalyr::DQuat, cyskalyr::DVec3>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(RigidTransform, detail::cyskalyr_schema::RigidFields<cyskalyr::Quat, cyskalyr::Vec3>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DRigidTransform,
                              detail::cyskalyr_schema::RigidFields<cyskalyr::DQuat, cyskalyr::DVec3>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(WorldRigidTransform,
                              detail::cyskalyr_schema::RigidFields<cyskalyr::Quat, cyskalyr::DVec3>);

// ---- Lot 1: matrices (memory layout) -------------------------------------------------------
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Mat3, detail::cyskalyr_schema::Columns3Fields<cyskalyr::Vec3>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DMat3, detail::cyskalyr_schema::Columns3Fields<cyskalyr::DVec3>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Mat4, detail::cyskalyr_schema::Columns4Fields<cyskalyr::Vec4>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DMat4, detail::cyskalyr_schema::Columns4Fields<cyskalyr::DVec4>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Mat3x4, detail::cyskalyr_schema::Rows3Fields<cyskalyr::Vec4>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DMat3x4, detail::cyskalyr_schema::Rows3Fields<cyskalyr::DVec4>);

// ---- Lot 1: bounding volumes and primitives ------------------------------------------------
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Aabb, detail::cyskalyr_schema::AabbFields<cyskalyr::Vec3>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DAabb, detail::cyskalyr_schema::AabbFields<cyskalyr::DVec3>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Sphere, detail::cyskalyr_schema::SphereFields<cyskalyr::Vec3, float>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DSphere, detail::cyskalyr_schema::SphereFields<cyskalyr::DVec3, double>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Plane, detail::cyskalyr_schema::PlaneFields<cyskalyr::Vec3, float>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DPlane, detail::cyskalyr_schema::PlaneFields<cyskalyr::DVec3, double>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Ray, detail::cyskalyr_schema::RayFields<cyskalyr::Vec3>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DRay, detail::cyskalyr_schema::RayFields<cyskalyr::DVec3>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Segment, detail::cyskalyr_schema::SegmentFields<cyskalyr::Vec3>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DSegment, detail::cyskalyr_schema::SegmentFields<cyskalyr::DVec3>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Capsule, detail::cyskalyr_schema::CapsuleFields<cyskalyr::Vec3, float>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DCapsule, detail::cyskalyr_schema::CapsuleFields<cyskalyr::DVec3, double>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Obb, detail::cyskalyr_schema::ObbFields<cyskalyr::Quat, cyskalyr::Vec3>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DObb, detail::cyskalyr_schema::ObbFields<cyskalyr::DQuat, cyskalyr::DVec3>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Triangle, detail::cyskalyr_schema::TriangleFields<cyskalyr::Vec3>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(DTriangle, detail::cyskalyr_schema::TriangleFields<cyskalyr::DVec3>);

// ---- Lot 1: colours (extra/Color.h) --------------------------------------------------------
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Color, detail::cyskalyr_schema::RgbaFields<float>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Color8, detail::cyskalyr_schema::RgbaFields<std::uint8_t>);
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Hsv, detail::cyskalyr_schema::HsvFields);

// ---- Lot 2: the register vector of CySkalyr 0.12 (linear/Vec3A.h) --------------------------
#if CYKIVE_CYSKALYR_HAS_VEC3A
CYKIVE_DETAIL_CYSKALYR_SCHEMA(Vec3A, detail::cyskalyr_schema::Vec3AFields);
#endif

#undef CYKIVE_DETAIL_CYSKALYR_SCHEMA

} // namespace cykive
