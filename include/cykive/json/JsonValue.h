#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "cykive/core/Limits.h"
#include "cykive/core/Status.h"

namespace cykive {

struct JsonValue;

using JsonArray = std::vector<JsonValue>;
using JsonObject = std::map<std::string, JsonValue, std::less<>>;

struct JsonValue {
    using Storage = std::variant<
        std::monostate,
        bool,
        int64_t,
        uint64_t,
        double,
        std::string,
        JsonArray,
        JsonObject>;

    Storage data;
    // Set by the parser for an integer literal (no fraction / exponent) that does not fit int64 or
    // uint64, e.g. -9223372036854775809. It is kept as the nearest double so floating-point
    // targets still accept it, but integer conversions (toInt64 / toUInt64) reject it instead of
    // silently clamping to the nearest representable bound. Not part of equality.
    bool integerLiteralOverflow = false;

    JsonValue() : data(std::monostate{}) {}
    JsonValue(std::nullptr_t) : data(std::monostate{}) {}
    JsonValue(bool v) : data(v) {}
    JsonValue(int32_t v) : data(static_cast<int64_t>(v)) {}
    JsonValue(int64_t v) : data(v) {}
    JsonValue(uint32_t v) : data(static_cast<uint64_t>(v)) {}
    JsonValue(uint64_t v) : data(v) {}
    JsonValue(double v) : data(v) {}
    JsonValue(float v) : data(static_cast<double>(v)) {}
    JsonValue(std::string v) : data(std::move(v)) {}
    JsonValue(std::string_view v) : data(std::string(v)) {}
    JsonValue(const char* v) : data(std::string(v != nullptr ? v : "")) {}
    JsonValue(JsonArray v) : data(std::move(v)) {}
    JsonValue(JsonObject v) : data(std::move(v)) {}

    [[nodiscard]] bool isNull() const noexcept { return std::holds_alternative<std::monostate>(data); }
    [[nodiscard]] bool isBool() const noexcept { return std::holds_alternative<bool>(data); }
    [[nodiscard]] bool isInt() const noexcept { return std::holds_alternative<int64_t>(data); }
    [[nodiscard]] bool isUInt() const noexcept { return std::holds_alternative<uint64_t>(data); }
    [[nodiscard]] bool isDouble() const noexcept { return std::holds_alternative<double>(data); }
    [[nodiscard]] bool isNumber() const noexcept { return isInt() || isUInt() || isDouble(); }
    [[nodiscard]] bool isString() const noexcept { return std::holds_alternative<std::string>(data); }
    [[nodiscard]] bool isArray() const noexcept { return std::holds_alternative<JsonArray>(data); }
    [[nodiscard]] bool isObject() const noexcept { return std::holds_alternative<JsonObject>(data); }

    [[nodiscard]] const JsonObject* asObject() const noexcept {
        return std::get_if<JsonObject>(&data);
    }
    [[nodiscard]] JsonObject* asObject() noexcept {
        return std::get_if<JsonObject>(&data);
    }
    [[nodiscard]] const JsonArray* asArray() const noexcept {
        return std::get_if<JsonArray>(&data);
    }
    [[nodiscard]] JsonArray* asArray() noexcept {
        return std::get_if<JsonArray>(&data);
    }
    [[nodiscard]] const std::string* asString() const noexcept {
        return std::get_if<std::string>(&data);
    }

    [[nodiscard]] Result<int64_t> toInt64() const {
        if (const auto* p = std::get_if<int64_t>(&data)) return *p;
        if (const auto* p = std::get_if<uint64_t>(&data)) {
            int64_t out = 0;
            if (!checkedUInt64ToInt64(*p, out)) {
                return Status::error(ErrorCode::TypeMismatch, "JSON unsigned integer overflows int64");
            }
            return out;
        }
        if (const auto* p = std::get_if<double>(&data)) {
            int64_t out = 0;
            if (integerLiteralOverflow) {
                return Status::error(ErrorCode::TypeMismatch, "JSON integer literal out of int64 range");
            }
            if (!checkedDoubleToInt64(*p, out, true)) {
                return Status::error(ErrorCode::TypeMismatch, "JSON number out of range or non-integer for int64");
            }
            return out;
        }
        return Status::error(ErrorCode::TypeMismatch, "JSON value is not an integer");
    }

    [[nodiscard]] Result<uint64_t> toUInt64() const {
        if (const auto* p = std::get_if<uint64_t>(&data)) return *p;
        if (const auto* p = std::get_if<int64_t>(&data)) {
            if (*p >= 0) return static_cast<uint64_t>(*p);
            return Status::error(ErrorCode::TypeMismatch, "Negative JSON integer for unsigned field");
        }
        if (const auto* p = std::get_if<double>(&data)) {
            uint64_t out = 0;
            if (integerLiteralOverflow) {
                return Status::error(ErrorCode::TypeMismatch, "JSON integer literal out of uint64 range");
            }
            if (!checkedDoubleToUInt64(*p, out, true)) {
                return Status::error(ErrorCode::TypeMismatch, "JSON number out of range or non-integer for uint64");
            }
            return out;
        }
        return Status::error(ErrorCode::TypeMismatch, "JSON value is not an unsigned integer");
    }

    [[nodiscard]] Result<double> toDouble() const {
        if (const auto* p = std::get_if<double>(&data)) return *p;
        if (const auto* p = std::get_if<int64_t>(&data)) return static_cast<double>(*p);
        if (const auto* p = std::get_if<uint64_t>(&data)) return static_cast<double>(*p);
        return Status::error(ErrorCode::TypeMismatch, "JSON value is not numeric");
    }

    [[nodiscard]] bool operator==(const JsonValue& other) const {
        return data == other.data;
    }
};

// Deterministic Base64 helpers for binary byte buffers in JSON.
[[nodiscard]] std::string encodeBase64(const uint8_t* data, size_t size);
[[nodiscard]] Result<std::vector<uint8_t>> decodeBase64(std::string_view encoded);

namespace detail {
enum class Base64DecodeResult : uint8_t { Ok, BadLength, BadCharacter, BadPadding };
// decodeBase64 into a caller-provided buffer (cleared first); same acceptance rules.
[[nodiscard]] Base64DecodeResult decodeBase64Into(std::string_view encoded, std::vector<uint8_t>& out);
} // namespace detail

// Strict UTF-8 validation (RFC 3629): rejects overlong forms, UTF-16 surrogates (U+D800..U+DFFF),
// code points above U+10FFFF and truncated / stray continuation bytes.
[[nodiscard]] bool isValidUtf8(std::string_view text) noexcept;

// Length of the well-formed UTF-8 sequence starting at text[offset] (1..4), or 0 when the bytes
// there are ill-formed (same rules as isValidUtf8). Requires offset < text.size().
[[nodiscard]] size_t utf8SequenceLengthAt(std::string_view text, size_t offset) noexcept;

} // namespace cykive
