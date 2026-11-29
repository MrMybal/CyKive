#include "cykive/json/JsonReader.h"

#include <charconv>
#include <cerrno>
#include <clocale>
#include <cstdlib>
#include <string>
#if defined(_LIBCPP_VERSION) && !defined(__cpp_lib_to_chars)
#include <locale.h>
#include <stdlib.h>
#if defined(__APPLE__)
#include <xlocale.h>
#endif
#endif
#include <cmath>
#include <cstdlib>

namespace cykive {

namespace {

// Locale-independent, round-trip-exact double parsing of an already validated JSON number.
// std::from_chars(double) is missing from libc++ before LLVM 20 (Android NDK, Apple clang), so
// those standard libraries fall back to strtod_l with the "C" locale (Android API 26+).
[[nodiscard]] bool parseJsonDouble(std::string_view token, double& out) {
#if defined(__cpp_lib_to_chars) || !defined(_LIBCPP_VERSION)
    auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), out);
    return ec == std::errc{} && ptr == token.data() + token.size();
#else
    static const locale_t cLocale = newlocale(LC_ALL_MASK, "C", static_cast<locale_t>(0));
    if (cLocale == static_cast<locale_t>(0)) {
        return false;
    }
    const std::string copy(token); // strtod_l needs a NUL-terminated string
    char* end = nullptr;
    errno = 0;
    out = strtod_l(copy.c_str(), &end, cLocale);
    if (end != copy.c_str() + copy.size()) {
        return false;
    }
    // Match std::from_chars: a non-zero literal that underflows to zero is out of range
    // (representable subnormals are accepted; overflow is rejected by the caller).
    if (errno == ERANGE && out == 0.0) {
        return false;
    }
    return true;
#endif
}

} // namespace

namespace {

class JsonParser {
public:
    JsonParser(std::string_view text, const JsonReadOptions& opts)
        : text_(text), opts_(opts), budget_(opts.limits.maxTotalAllocationBytes) {}

    Result<JsonValue> parse() {
        Status st = skipWsAndComments();
        if (!st) return st;
        auto val = parseValue(0);
        if (!val) return val.status();
        st = skipWsAndComments();
        if (!st) return st;
        if (pos_ != text_.size()) {
            return Status::error(ErrorCode::JsonParseError, "Unexpected trailing content in JSON");
        }
        return val;
    }

private:
    bool eof() const noexcept { return pos_ >= text_.size(); }
    char peek() const noexcept { return text_[pos_]; }

    Status skipWsAndComments() {
        while (!eof()) {
            const char c = peek();
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
                continue;
            }
            if (opts_.allowComments && c == '/' && pos_ + 1 < text_.size()) {
                if (text_[pos_ + 1] == '/') {
                    pos_ += 2;
                    while (!eof() && text_[pos_] != '\n') ++pos_;
                    continue;
                }
                if (text_[pos_ + 1] == '*') {
                    pos_ += 2;
                    bool closed = false;
                    while (pos_ + 1 < text_.size()) {
                        if (text_[pos_] == '*' && text_[pos_ + 1] == '/') {
                            pos_ += 2;
                            closed = true;
                            break;
                        }
                        ++pos_;
                    }
                    if (!closed) {
                        return Status::error(ErrorCode::JsonParseError, "Unterminated block comment");
                    }
                    continue;
                }
            }
            break;
        }
        return Status::ok();
    }

    Result<JsonValue> parseValue(uint32_t depth) {
        if (depth > opts_.limits.maxDepth) {
            return Status::error(ErrorCode::DepthLimitExceeded, "JSON nesting depth exceeded");
        }
        Status st = skipWsAndComments();
        if (!st) return st;
        if (eof()) {
            return Status::error(ErrorCode::UnexpectedEof, "Unexpected EOF in JSON value");
        }

        const char c = peek();
        if (c == '{') return parseObject(depth + 1);
        if (c == '[') return parseArray(depth + 1);
        if (c == '"') {
            auto s = parseString();
            if (!s) return s.status();
            return JsonValue(std::move(s.value()));
        }
        if (c == 't') return parseLiteral("true", JsonValue(true));
        if (c == 'f') return parseLiteral("false", JsonValue(false));
        if (c == 'n') return parseLiteral("null", JsonValue(nullptr));
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber();

        return Status::error(ErrorCode::JsonParseError, "Unexpected token in JSON");
    }

    Result<JsonValue> parseLiteral(std::string_view lit, JsonValue val) {
        if (text_.substr(pos_, lit.size()) != lit) {
            return Status::error(ErrorCode::JsonParseError, "Invalid JSON literal");
        }
        pos_ += lit.size();
        return val;
    }

    static bool parseHex4(std::string_view sv, size_t offset, uint32_t& out) noexcept {
        if (offset + 4 > sv.size()) return false;
        uint32_t val = 0;
        for (size_t i = 0; i < 4; ++i) {
            const char c = sv[offset + i];
            val <<= 4U;
            if (c >= '0' && c <= '9') val |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') val |= static_cast<uint32_t>(10 + (c - 'a'));
            else if (c >= 'A' && c <= 'F') val |= static_cast<uint32_t>(10 + (c - 'A'));
            else return false;
        }
        out = val;
        return true;
    }

    static void appendUtf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7FU) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FFU) {
            out.push_back(static_cast<char>(0xC0U | (cp >> 6U)));
            out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
        } else if (cp <= 0xFFFFU) {
            out.push_back(static_cast<char>(0xE0U | (cp >> 12U)));
            out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
        } else {
            out.push_back(static_cast<char>(0xF0U | (cp >> 18U)));
            out.push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
            out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
        }
    }

    Result<std::string> parseString() {
        if (eof() || peek() != '"') {
            return Status::error(ErrorCode::JsonParseError, "Expected '\"' at start of JSON string");
        }
        ++pos_;
        std::string out;
        while (!eof()) {
            const unsigned char c = static_cast<unsigned char>(text_[pos_++]);
            if (c == '"') {
                Status st = budget_.tryReserve(out.size());
                if (!st) return st;
                return out;
            }
            if (c < 0x20) {
                return Status::error(ErrorCode::JsonParseError, "Unescaped control char in JSON string");
            }
            if (c == '\\') {
                if (eof()) {
                    return Status::error(ErrorCode::UnexpectedEof, "EOF in string escape");
                }
                const char esc = text_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!parseHex4(text_, pos_, cp)) {
                            return Status::error(ErrorCode::JsonParseError, "Invalid \\uXXXX escape");
                        }
                        pos_ += 4;
                        if (cp >= 0xDC00U && cp <= 0xDFFFU) {
                            return Status::error(ErrorCode::JsonParseError, "Unpaired low surrogate in JSON \\u escape");
                        }
                        if (cp >= 0xD800U && cp <= 0xDBFFU) {
                            uint32_t low = 0;
                            if (pos_ + 6 > text_.size() || text_[pos_] != '\\' || text_[pos_ + 1] != 'u' ||
                                !parseHex4(text_, pos_ + 2, low) || low < 0xDC00U || low > 0xDFFFU) {
                                return Status::error(ErrorCode::JsonParseError, "Unpaired high surrogate in JSON \\u escape");
                            }
                            pos_ += 6;
                            cp = 0x10000U + (((cp - 0xD800U) << 10U) | (low - 0xDC00U));
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default:
                        return Status::error(ErrorCode::JsonParseError, "Unknown escape sequence in JSON");
                }
            } else if (c >= 0x80U) {
                // Raw (unescaped) non-ASCII bytes must form one well-formed UTF-8 sequence.
                const size_t seqStart = pos_ - 1;
                const size_t len = utf8SequenceLengthAt(text_, seqStart);
                if (len == 0) {
                    return Status::error(ErrorCode::JsonParseError, "Invalid UTF-8 in JSON string");
                }
                out.append(text_.substr(seqStart, len));
                pos_ = seqStart + len;
            } else {
                out.push_back(static_cast<char>(c));
            }
            if (out.size() > opts_.limits.maxStringBytes) {
                return Status::error(ErrorCode::LimitExceeded, "JSON string exceeds maxStringBytes");
            }
            if (out.size() > budget_.maxBytes() - budget_.allocatedBytes()) {
                return Status::error(ErrorCode::AllocationLimitExceeded, "JSON string exceeds allocation budget");
            }
        }
        return Status::error(ErrorCode::UnexpectedEof, "Unterminated JSON string");
    }

    Result<JsonValue> parseNumber() {
        const size_t start = pos_;
        bool negative = false;
        bool isFloat = false;

        if (!eof() && peek() == '-') {
            negative = true;
            ++pos_;
        }
        if (eof()) {
            return Status::error(ErrorCode::JsonParseError, "Incomplete JSON number");
        }
        if (peek() == '0') {
            ++pos_;
        } else if (peek() >= '1' && peek() <= '9') {
            while (!eof() && peek() >= '0' && peek() <= '9') ++pos_;
        } else {
            return Status::error(ErrorCode::JsonParseError, "Invalid JSON number");
        }

        if (!eof() && peek() == '.') {
            isFloat = true;
            ++pos_;
            if (eof() || peek() < '0' || peek() > '9') {
                return Status::error(ErrorCode::JsonParseError, "Invalid fractional part in JSON number");
            }
            while (!eof() && peek() >= '0' && peek() <= '9') ++pos_;
        }
        if (!eof() && (peek() == 'e' || peek() == 'E')) {
            isFloat = true;
            ++pos_;
            if (!eof() && (peek() == '+' || peek() == '-')) ++pos_;
            if (eof() || peek() < '0' || peek() > '9') {
                return Status::error(ErrorCode::JsonParseError, "Invalid exponent in JSON number");
            }
            while (!eof() && peek() >= '0' && peek() <= '9') ++pos_;
        }

        const std::string_view token = text_.substr(start, pos_ - start);
        if (!isFloat) {
            if (negative) {
                int64_t iv = 0;
                auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), iv);
                if (ec == std::errc{} && ptr == token.data() + token.size()) {
                    return JsonValue(iv);
                }
            } else {
                uint64_t uv = 0;
                auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), uv);
                if (ec == std::errc{} && ptr == token.data() + token.size()) {
                    return JsonValue(uv);
                }
            }
        }
        double dv = 0.0;
        if (!parseJsonDouble(token, dv) || !std::isfinite(dv)) {
            return Status::error(ErrorCode::JsonParseError, "Out-of-range JSON number");
        }
        JsonValue result(dv);
        // An integer literal outside [INT64_MIN, UINT64_MAX] is only usable by floating-point
        // targets: integer conversions must reject it rather than clamp (e.g. a literal just below
        // INT64_MIN rounds to exactly -2^63 as a double).
        result.integerLiteralOverflow = !isFloat;
        return result;
    }

    Result<JsonValue> parseArray(uint32_t depth) {
        ++pos_; // skip '['
        JsonArray arr;
        Status st = skipWsAndComments();
        if (!st) return st;
        if (!eof() && peek() == ']') {
            ++pos_;
            return JsonValue(std::move(arr));
        }
        while (true) {
            if (arr.size() >= opts_.limits.maxSequenceElements) {
                return Status::error(ErrorCode::LimitExceeded, "JSON array exceeds maxSequenceElements");
            }
            auto elem = parseValue(depth);
            if (!elem) return elem.status();
            st = budget_.tryReserve(sizeof(JsonValue));
            if (!st) return st;
            arr.push_back(std::move(elem.value()));

            st = skipWsAndComments();
            if (!st) return st;
            if (eof()) {
                return Status::error(ErrorCode::UnexpectedEof, "Unterminated JSON array");
            }
            if (peek() == ']') {
                ++pos_;
                return JsonValue(std::move(arr));
            }
            if (peek() != ',') {
                return Status::error(ErrorCode::JsonParseError, "Expected ',' or ']' in JSON array");
            }
            ++pos_;
            st = skipWsAndComments();
            if (!st) return st;
            if (opts_.allowTrailingCommas && !eof() && peek() == ']') {
                ++pos_;
                return JsonValue(std::move(arr));
            }
        }
    }

    Result<JsonValue> parseObject(uint32_t depth) {
        ++pos_; // skip '{'
        JsonObject obj;
        Status st = skipWsAndComments();
        if (!st) return st;
        if (!eof() && peek() == '}') {
            ++pos_;
            return JsonValue(std::move(obj));
        }
        while (true) {
            // The parser cannot tell a struct object from a string-keyed map object, so it applies
            // the generic container limit here. ReadLimits::maxStructFields is enforced when an
            // object is read as a struct (JsonReader::readStructDirect), maps use
            // maxSequenceElements (JsonReader map branch).
            if (obj.size() >= opts_.limits.maxSequenceElements) {
                return Status::error(ErrorCode::LimitExceeded, "JSON object exceeds maxSequenceElements");
            }
            st = skipWsAndComments();
            if (!st) return st;
            auto key = parseString();
            if (!key) return key.status();
            st = skipWsAndComments();
            if (!st) return st;
            if (eof() || peek() != ':') {
                return Status::error(ErrorCode::JsonParseError, "Expected ':' after JSON key");
            }
            ++pos_;
            auto val = parseValue(depth);
            if (!val) return val.status();
            st = budget_.tryReserve(sizeof(JsonValue) + key.value().size());
            if (!st) return st;
            obj.insert_or_assign(std::move(key.value()), std::move(val.value()));

            st = skipWsAndComments();
            if (!st) return st;
            if (eof()) {
                return Status::error(ErrorCode::UnexpectedEof, "Unterminated JSON object");
            }
            if (peek() == '}') {
                ++pos_;
                return JsonValue(std::move(obj));
            }
            if (peek() != ',') {
                return Status::error(ErrorCode::JsonParseError, "Expected ',' or '}' in JSON object");
            }
            ++pos_;
            st = skipWsAndComments();
            if (!st) return st;
            if (opts_.allowTrailingCommas && !eof() && peek() == '}') {
                ++pos_;
                return JsonValue(std::move(obj));
            }
        }
    }

    std::string_view text_;
    size_t pos_ = 0;
    JsonReadOptions opts_;
    AllocationBudget budget_;
};

} // namespace

Result<JsonValue> JsonReader::parseJson(std::string_view text, const JsonReadOptions& options) {
    JsonParser parser(text, options);
    return parser.parse();
}

} // namespace cykive
