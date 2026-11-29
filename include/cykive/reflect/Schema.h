#pragma once

#include <concepts>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "cykive/core/Hash.h"
#include "cykive/core/Types.h"
#include "cykive/reflect/FieldMeta.h"

namespace cykive {

template <typename T, typename Enable = void>
struct TypeSchema;

template <typename E, typename Enable = void>
struct EnumSchema;

template <typename T>
concept HasTypeSchema = requires {
    { TypeSchema<std::remove_cvref_t<T>>::kTypeName } -> std::convertible_to<std::string_view>;
    { TypeSchema<std::remove_cvref_t<T>>::kVersion } -> std::convertible_to<SchemaVersion>;
};

template <typename E>
concept HasEnumSchema = std::is_enum_v<std::remove_cvref_t<E>> && requires {
    { EnumSchema<std::remove_cvref_t<E>>::kTypeName } -> std::convertible_to<std::string_view>;
    { EnumSchema<std::remove_cvref_t<E>>::entries() };
};

template <typename T>
concept HasVirtualTypeId = requires(const T& obj) {
    { obj.cykiveTypeId() } -> std::convertible_to<TypeId>;
};

template <typename T>
[[nodiscard]] constexpr std::string_view typeNameOf() noexcept {
    using U = std::remove_cvref_t<T>;
    if constexpr (HasTypeSchema<U>) {
        return TypeSchema<U>::kTypeName;
    } else if constexpr (HasEnumSchema<U>) {
        return EnumSchema<U>::kTypeName;
    } else if constexpr (std::is_same_v<U, bool>) {
        return "cykive.bool";
    } else if constexpr (std::is_same_v<U, int8_t>) {
        return "cykive.i8";
    } else if constexpr (std::is_same_v<U, int16_t>) {
        return "cykive.i16";
    } else if constexpr (std::is_same_v<U, int32_t>) {
        return "cykive.i32";
    } else if constexpr (std::is_same_v<U, int64_t>) {
        return "cykive.i64";
    } else if constexpr (std::is_same_v<U, uint8_t>) {
        return "cykive.u8";
    } else if constexpr (std::is_same_v<U, uint16_t>) {
        return "cykive.u16";
    } else if constexpr (std::is_same_v<U, uint32_t>) {
        return "cykive.u32";
    } else if constexpr (std::is_same_v<U, uint64_t>) {
        return "cykive.u64";
    } else if constexpr (std::is_same_v<U, float>) {
        return "cykive.f32";
    } else if constexpr (std::is_same_v<U, double>) {
        return "cykive.f64";
    } else if constexpr (std::is_same_v<U, std::string>) {
        return "cykive.string";
    } else if constexpr (std::is_same_v<U, std::byte>) {
        return "cykive.byte";
    } else {
        return "cykive.anonymous";
    }
}

[[nodiscard]] constexpr TypeId combineTypeId(TypeId seed, TypeId component) noexcept {
    uint64_t h = seed ^ (component + 0x9E3779B97F4A7C15ULL + (seed << 6U) + (seed >> 2U));
    h ^= h >> 33U;
    h *= 0xFF51AFD7ED558CCDULL;
    h ^= h >> 33U;
    h *= 0xC4CEB9FE1A85EC53ULL;
    h ^= h >> 33U;
    return h == kInvalidTypeId ? 1ULL : h;
}

// Extensible compile-time & runtime canonical TypeIdentity (specialized for STL containers in StlAdapters.h).
template <typename T, typename Enable = void>
struct TypeIdentity {
    [[nodiscard]] static constexpr TypeId id() noexcept {
        const std::string_view n = typeNameOf<T>();
        if (n == "cykive.anonymous") {
            return kInvalidTypeId;
        }
        return typeIdFromName(n);
    }

    [[nodiscard]] static std::string name() {
        return std::string(typeNameOf<T>());
    }
};

template <typename T>
[[nodiscard]] constexpr TypeId typeIdOf() noexcept {
    return TypeIdentity<std::remove_cvref_t<T>>::id();
}

template <typename T>
[[nodiscard]] std::string canonicalTypeNameOf() {
    return TypeIdentity<std::remove_cvref_t<T>>::name();
}

template <typename T>
[[nodiscard]] constexpr SchemaVersion schemaVersionOf() noexcept {
    using U = std::remove_cvref_t<T>;
    if constexpr (HasTypeSchema<U>) {
        return TypeSchema<U>::kVersion;
    } else {
        return 1;
    }
}

// Lightweight per-field description handed to hot-path visitors that opt in with
// `static constexpr bool kLightweightFieldMeta = true;`. It never allocates: the name is a
// view on the literal passed to `field<Id>("name", ...)`, and aliases/category/tooltip are
// dropped (they only matter to inspectors / JSON). Such visitors implement
//   template <typename Owner, typename MemberT>
//   void onField(const FieldInfo& info, MemberT Owner::* ptr, const MemberT* defaultVal);
// and may declare `static constexpr bool kNeedsFieldDefaults = false;` to skip storing
// `.defaultValue(...)` (defaultVal is then always nullptr).
struct FieldInfo {
    FieldId id = kInvalidFieldId;
    std::string_view name;
    FieldFlags flags = FieldFlags::None;
    RangeMeta range{};
    bool hasDefault = false;
};

namespace detail {
template <typename Visitor>
[[nodiscard]] consteval bool isLightweightVisitor() {
    if constexpr (requires { Visitor::kLightweightFieldMeta; }) {
        return Visitor::kLightweightFieldMeta;
    } else {
        return false;
    }
}

template <typename Visitor>
[[nodiscard]] consteval bool visitorNeedsDefaults() {
    if constexpr (requires { Visitor::kNeedsFieldDefaults; }) {
        return Visitor::kNeedsFieldDefaults;
    } else {
        return true;
    }
}

struct NoStoredDefault {};
} // namespace detail

// Fluent field declaration handle. Commits to the visitor when destroyed at the end of the
// full-expression so chained calls (.defaultValue, .alias, .range, .flags, ...) are all captured.
template <typename Visitor, typename Owner, typename MemberT>
class FieldBuilder {
    static constexpr bool kLite = detail::isLightweightVisitor<Visitor>();
    static constexpr bool kStoreDefault = detail::visitorNeedsDefaults<Visitor>();
    using MetaT = std::conditional_t<kLite, FieldInfo, FieldMeta>;
    using DefaultStorage =
        std::conditional_t<kStoreDefault, std::optional<MemberT>, detail::NoStoredDefault>;

public:
    FieldBuilder(Visitor& visitor, FieldId id, std::string_view name, MemberT Owner::* memberPtr)
        : visitor_(visitor), memberPtr_(memberPtr) {
        meta_.id = id;
        if constexpr (kLite) {
            meta_.name = name;
        } else {
            meta_.name = std::string(name);
        }
    }

    ~FieldBuilder() {
        if (!committed_) {
            committed_ = true;
            const MemberT* def = nullptr;
            if constexpr (kStoreDefault) {
                def = defaultValue_ ? &(*defaultValue_) : nullptr;
            }
            visitor_.template onField<Owner, MemberT>(meta_, memberPtr_, def);
        }
    }

    FieldBuilder(const FieldBuilder&) = delete;
    FieldBuilder& operator=(const FieldBuilder&) = delete;
    FieldBuilder(FieldBuilder&&) = delete;
    FieldBuilder& operator=(FieldBuilder&&) = delete;

    FieldBuilder& defaultValue(MemberT value) {
        if constexpr (kStoreDefault) {
            defaultValue_.emplace(std::move(value));
        } else {
            (void)value;
        }
        meta_.hasDefault = true;
        return *this;
    }

    FieldBuilder& alias(std::string_view aliasName) {
        if constexpr (!kLite) {
            meta_.aliases.emplace_back(aliasName);
        } else {
            (void)aliasName;
        }
        return *this;
    }

    FieldBuilder& range(double minVal, double maxVal, double stepVal = 0.0) {
        meta_.range.hasRange = true;
        meta_.range.minValue = minVal;
        meta_.range.maxValue = maxVal;
        meta_.range.step = stepVal;
        return *this;
    }

    FieldBuilder& category(std::string_view cat) {
        if constexpr (!kLite) {
            meta_.category = std::string(cat);
        } else {
            (void)cat;
        }
        return *this;
    }

    FieldBuilder& tooltip(std::string_view tip) {
        if constexpr (!kLite) {
            meta_.tooltip = std::string(tip);
        } else {
            (void)tip;
        }
        return *this;
    }

    FieldBuilder& flags(FieldFlags f) {
        meta_.flags |= f;
        return *this;
    }

    FieldBuilder& deprecated() {
        meta_.flags |= FieldFlags::Deprecated;
        return *this;
    }

    FieldBuilder& transient() {
        meta_.flags |= FieldFlags::Transient;
        return *this;
    }

private:
    Visitor& visitor_;
    MemberT Owner::* memberPtr_;
    MetaT meta_{};
    DefaultStorage defaultValue_{};
    bool committed_ = false;
};

// Base helper CRTP/wrapper for schema visitors that implement:
//   template <typename Owner, typename MemberT>
//   void onField(FieldMeta& meta, MemberT Owner::* ptr, const MemberT* defaultVal);
// Optional hook for UnknownFieldsBag:
//   template <typename Owner, typename BagT>
//   void onUnknownFields(BagT Owner::* ptr);
template <typename DerivedVisitor>
class SchemaVisitorBase {
public:
    template <FieldId Id, typename Owner, typename MemberT>
    FieldBuilder<DerivedVisitor, Owner, MemberT> field(
        std::string_view name,
        MemberT Owner::* memberPtr) {
        static_assert(Id != kInvalidFieldId, "FieldId must be non-zero");
        return FieldBuilder<DerivedVisitor, Owner, MemberT>(
            static_cast<DerivedVisitor&>(*this), Id, name, memberPtr);
    }

    template <typename Owner, typename BagT>
    void unknownFields(BagT Owner::* bagPtr) {
        if constexpr (requires(DerivedVisitor& v) { v.onUnknownFields(bagPtr); }) {
            static_cast<DerivedVisitor&>(*this).onUnknownFields(bagPtr);
        }
    }
};

template <HasTypeSchema T, typename Visitor>
void describeType(Visitor& visitor) {
    TypeSchema<std::remove_cvref_t<T>>::describe(visitor);
}

} // namespace cykive
