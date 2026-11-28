#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "cykive/core/Status.h"
#include "cykive/core/Types.h"

namespace cykive {

enum class ValueKind : uint8_t {
    Null = 0,
    Bool,
    Int8,
    Int16,
    Int32,
    Int64,
    UInt8,
    UInt16,
    UInt32,
    UInt64,
    Float32,
    Float64,
    String,
    Bytes,
    Enum,
    Struct,
    Sequence,
    Map,
    Optional,
    Variant,
    PolymorphicPtr
};

[[nodiscard]] constexpr std::string_view valueKindName(ValueKind kind) noexcept {
    switch (kind) {
        case ValueKind::Null: return "Null";
        case ValueKind::Bool: return "Bool";
        case ValueKind::Int8: return "Int8";
        case ValueKind::Int16: return "Int16";
        case ValueKind::Int32: return "Int32";
        case ValueKind::Int64: return "Int64";
        case ValueKind::UInt8: return "UInt8";
        case ValueKind::UInt16: return "UInt16";
        case ValueKind::UInt32: return "UInt32";
        case ValueKind::UInt64: return "UInt64";
        case ValueKind::Float32: return "Float32";
        case ValueKind::Float64: return "Float64";
        case ValueKind::String: return "String";
        case ValueKind::Bytes: return "Bytes";
        case ValueKind::Enum: return "Enum";
        case ValueKind::Struct: return "Struct";
        case ValueKind::Sequence: return "Sequence";
        case ValueKind::Map: return "Map";
        case ValueKind::Optional: return "Optional";
        case ValueKind::Variant: return "Variant";
        case ValueKind::PolymorphicPtr: return "PolymorphicPtr";
    }
    return "Unknown";
}

struct RangeMeta {
    bool hasRange = false;
    double minValue = 0.0;
    double maxValue = 0.0;
    double step = 0.0;
};

struct EnumEntry {
    std::string name;
    int64_t value = 0;
};

struct FieldMeta {
    FieldId id = kInvalidFieldId;
    std::string name;
    std::vector<std::string> aliases;
    std::string category;
    std::string tooltip;
    FieldFlags flags = FieldFlags::None;
    RangeMeta range{};
    ValueKind valueKind = ValueKind::Struct;
    WireType wireType = WireType::Struct;
    TypeId fieldTypeId = kInvalidTypeId;
    bool hasDefault = false;

    [[nodiscard]] bool matchesNameOrAlias(std::string_view candidate) const noexcept {
        if (name == candidate) {
            return true;
        }
        for (const auto& a : aliases) {
            if (a == candidate) {
                return true;
            }
        }
        return false;
    }
};

struct DynamicValue {
    using Storage = std::variant<
        std::monostate,
        bool,
        int64_t,
        uint64_t,
        double,
        std::string,
        std::vector<uint8_t>>;

    Storage data;

    DynamicValue() = default;
    DynamicValue(std::monostate) : data(std::monostate{}) {}
    DynamicValue(bool v) : data(v) {}
    DynamicValue(int64_t v) : data(v) {}
    DynamicValue(int32_t v) : data(static_cast<int64_t>(v)) {}
    DynamicValue(uint64_t v) : data(v) {}
    DynamicValue(uint32_t v) : data(static_cast<uint64_t>(v)) {}
    DynamicValue(double v) : data(v) {}
    DynamicValue(float v) : data(static_cast<double>(v)) {}
    DynamicValue(std::string v) : data(std::move(v)) {}
    DynamicValue(std::string_view v) : data(std::string(v)) {}
    DynamicValue(const char* v) : data(std::string(v != nullptr ? v : "")) {}
    DynamicValue(std::vector<uint8_t> v) : data(std::move(v)) {}

    [[nodiscard]] bool isNull() const noexcept {
        return std::holds_alternative<std::monostate>(data);
    }

    [[nodiscard]] bool isBool() const noexcept {
        return std::holds_alternative<bool>(data);
    }

    [[nodiscard]] bool isInt() const noexcept {
        return std::holds_alternative<int64_t>(data);
    }

    [[nodiscard]] bool isUInt() const noexcept {
        return std::holds_alternative<uint64_t>(data);
    }

    [[nodiscard]] bool isDouble() const noexcept {
        return std::holds_alternative<double>(data);
    }

    [[nodiscard]] bool isString() const noexcept {
        return std::holds_alternative<std::string>(data);
    }

    [[nodiscard]] bool isBytes() const noexcept {
        return std::holds_alternative<std::vector<uint8_t>>(data);
    }

    [[nodiscard]] Result<bool> asBool() const {
        if (const auto* p = std::get_if<bool>(&data)) {
            return *p;
        }
        return Status::error(ErrorCode::TypeMismatch, "DynamicValue is not bool");
    }

    [[nodiscard]] Result<int64_t> asInt64() const {
        if (const auto* p = std::get_if<int64_t>(&data)) {
            return *p;
        }
        if (const auto* p = std::get_if<uint64_t>(&data)) {
            return static_cast<int64_t>(*p);
        }
        return Status::error(ErrorCode::TypeMismatch, "DynamicValue is not signed integer");
    }

    [[nodiscard]] Result<uint64_t> asUInt64() const {
        if (const auto* p = std::get_if<uint64_t>(&data)) {
            return *p;
        }
        if (const auto* p = std::get_if<int64_t>(&data)) {
            if (*p >= 0) {
                return static_cast<uint64_t>(*p);
            }
        }
        return Status::error(ErrorCode::TypeMismatch, "DynamicValue is not unsigned integer");
    }

    [[nodiscard]] Result<double> asDouble() const {
        if (const auto* p = std::get_if<double>(&data)) {
            return *p;
        }
        if (const auto* p = std::get_if<int64_t>(&data)) {
            return static_cast<double>(*p);
        }
        if (const auto* p = std::get_if<uint64_t>(&data)) {
            return static_cast<double>(*p);
        }
        return Status::error(ErrorCode::TypeMismatch, "DynamicValue is not numeric");
    }

    [[nodiscard]] Result<std::string> asString() const {
        if (const auto* p = std::get_if<std::string>(&data)) {
            return *p;
        }
        return Status::error(ErrorCode::TypeMismatch, "DynamicValue is not string");
    }

    [[nodiscard]] bool operator==(const DynamicValue& other) const = default;
};

} // namespace cykive
