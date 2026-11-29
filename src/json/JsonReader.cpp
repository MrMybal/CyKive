#include "cykive/json/JsonReader.h"

#include <algorithm>
#include <charconv>
#include <cerrno>
#include <clocale>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <string>
#if defined(_LIBCPP_VERSION) && !defined(__cpp_lib_to_chars) && !defined(__ANDROID__)
#include <locale.h>
#include <stdlib.h>
#if defined(__APPLE__)
#include <xlocale.h>
#endif
#endif

namespace cykive {

namespace {

// Locale-independent, round-trip-exact double parsing of an already validated JSON number.
// std::from_chars(double) is missing from libc++ before LLVM 20 (Android NDK, Apple clang), so
// those standard libraries fall back to the C library:
//  - Android: bionic's strtod is locale-independent (bionic has no LC_NUMERIC data; the decimal
//    separator is always '.'), so plain std::strtod is used on every API level. strtod_l only
//    exists from API 26, which would otherwise make JSON unusable on older devices.
//  - Other libc++ platforms (Apple): strtod_l with the "C" locale.
[[nodiscard]] bool parseJsonDouble(std::string_view token, double& out) {
#if defined(__cpp_lib_to_chars) || !defined(_LIBCPP_VERSION)
    auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), out);
    return ec == std::errc{} && ptr == token.data() + token.size();
#else
#if !defined(__ANDROID__)
    static const locale_t cLocale = newlocale(LC_ALL_MASK, "C", static_cast<locale_t>(0));
    if (cLocale == static_cast<locale_t>(0)) {
        return false;
    }
#endif
    // The C functions need a NUL-terminated string; short tokens avoid a heap copy.
    char stackBuf[128];
    std::string heapCopy;
    const char* cstr = nullptr;
    if (token.size() < sizeof(stackBuf)) {
        std::memcpy(stackBuf, token.data(), token.size());
        stackBuf[token.size()] = '\0';
        cstr = stackBuf;
    } else {
        heapCopy.assign(token.data(), token.size());
        cstr = heapCopy.c_str();
    }
    char* end = nullptr;
    errno = 0;
#if defined(__ANDROID__)
    out = std::strtod(cstr, &end);
#else
    out = strtod_l(cstr, &end, cLocale);
#endif
    if (end != cstr + token.size()) {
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

// Converts a scanned JSON number token (grammar already checked) exactly like the tree parser:
// integer literals become int64 (negative) / uint64, anything else or an out-of-range integer a
// finite double. Returns false for a literal that has no finite double value.
[[nodiscard]] bool jsonNumberFromToken(std::string_view token, bool isFloat, bool negative, JsonValue& out) {
    if (!isFloat) {
        if (negative) {
            int64_t iv = 0;
            auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), iv);
            if (ec == std::errc{} && ptr == token.data() + token.size()) {
                out = JsonValue(iv);
                return true;
            }
        } else {
            uint64_t uv = 0;
            auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), uv);
            if (ec == std::errc{} && ptr == token.data() + token.size()) {
                out = JsonValue(uv);
                return true;
            }
        }
    }
    double dv = 0.0;
    if (!parseJsonDouble(token, dv) || !std::isfinite(dv)) {
        return false;
    }
    out = JsonValue(dv);
    // An integer literal outside [INT64_MIN, UINT64_MAX] is only usable by floating-point
    // targets: integer conversions must reject it rather than clamp (e.g. a literal just below
    // INT64_MIN rounds to exactly -2^63 as a double).
    out.integerLiteralOverflow = !isFloat;
    return true;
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
        JsonValue result;
        if (!jsonNumberFromToken(token, isFloat, negative, result)) {
            return Status::error(ErrorCode::JsonParseError, "Out-of-range JSON number");
        }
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

namespace {

// Arrays with at least this many elements get their element count recorded by the validation
// pass, so the pull reader can size a std::vector without a counting scan.
constexpr size_t kCountedArrayThreshold = 16;

constexpr uint64_t kOnes = 0x0101010101010101ULL;
constexpr uint64_t kHighs = 0x8080808080808080ULL;

[[nodiscard]] inline uint64_t loadWord(const char* p) noexcept {
    uint64_t w = 0;
    std::memcpy(&w, p, sizeof w);
    return w;
}

[[nodiscard]] inline uint64_t byteEquals(uint64_t w, unsigned char c) noexcept {
    const uint64_t x = w ^ (kOnes * c);
    return (x - kOnes) & ~x & kHighs;
}

// None of the 8 bytes is '"', '\\', a control character (< 0x20) or non-ASCII (>= 0x80).
[[nodiscard]] inline bool isPlainStringWord(const char* p) noexcept {
    const uint64_t w = loadWord(p);
    const uint64_t below20 = (w - kOnes * 0x20U) & ~w & kHighs;
    return ((w & kHighs) | below20 | byteEquals(w, '"') | byteEquals(w, '\\')) == 0;
}

// None of the 8 bytes is '"' or '\\' (validated text: only those end a plain run).
[[nodiscard]] inline bool hasNoQuoteOrBackslash(const char* p) noexcept {
    const uint64_t w = loadWord(p);
    return (byteEquals(w, '"') | byteEquals(w, '\\')) == 0;
}

[[nodiscard]] bool readHex4(std::string_view sv, size_t offset, uint32_t& out) noexcept {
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

// UTF-8 encoding of a code point (same bytes as the tree parser's appendUtf8).
[[nodiscard]] size_t encodeUtf8(uint32_t cp, unsigned char (&buf)[4]) noexcept {
    if (cp <= 0x7FU) {
        buf[0] = static_cast<unsigned char>(cp);
        return 1;
    }
    if (cp <= 0x7FFU) {
        buf[0] = static_cast<unsigned char>(0xC0U | (cp >> 6U));
        buf[1] = static_cast<unsigned char>(0x80U | (cp & 0x3FU));
        return 2;
    }
    if (cp <= 0xFFFFU) {
        buf[0] = static_cast<unsigned char>(0xE0U | (cp >> 12U));
        buf[1] = static_cast<unsigned char>(0x80U | ((cp >> 6U) & 0x3FU));
        buf[2] = static_cast<unsigned char>(0x80U | (cp & 0x3FU));
        return 3;
    }
    buf[0] = static_cast<unsigned char>(0xF0U | (cp >> 18U));
    buf[1] = static_cast<unsigned char>(0x80U | ((cp >> 12U) & 0x3FU));
    buf[2] = static_cast<unsigned char>(0x80U | ((cp >> 6U) & 0x3FU));
    buf[3] = static_cast<unsigned char>(0x80U | (cp & 0x3FU));
    return 4;
}

// Validation pass of the pull reader: accepts exactly the documents JsonParser accepts (same
// grammar, JSONC options, UTF-8 / escape rules, depth, element, string and allocation-budget
// limits) without building values. Returns Fallback when the tree parser's answer depends on
// key de-duplication (an object with duplicate keys, or an object reaching the element limit):
// readFromString then uses the tree path for the whole document.
class JsonValidator {
public:
    enum class Outcome : uint8_t { Ok, Invalid, Fallback };

    JsonValidator(std::string_view text, const JsonReadOptions& opts, std::vector<std::pair<size_t, size_t>>& counts)
        : text_(text),
          d_(text.data()),
          n_(text.size()),
          opts_(opts),
          maxBudget_(opts.limits.maxTotalAllocationBytes),
          counts_(counts) {}

    Outcome run() {
        if (!skipWs()) return Outcome::Invalid;
        const Outcome o = value(0);
        if (o != Outcome::Ok) return o;
        if (!skipWs()) return Outcome::Invalid;
        return pos_ == n_ ? Outcome::Ok : Outcome::Invalid;
    }

private:
    // AllocationBudget::tryReserve of the tree parser.
    [[nodiscard]] bool reserve(uint64_t bytes) noexcept {
        if (bytes > maxBudget_ || used_ > maxBudget_ - bytes) return false;
        used_ += bytes;
        return true;
    }

    [[nodiscard]] bool skipWs() noexcept {
        while (pos_ < n_) {
            const char c = d_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
                continue;
            }
            if (opts_.allowComments && c == '/' && pos_ + 1 < n_) {
                if (d_[pos_ + 1] == '/') {
                    pos_ += 2;
                    while (pos_ < n_ && d_[pos_] != '\n') ++pos_;
                    continue;
                }
                if (d_[pos_ + 1] == '*') {
                    pos_ += 2;
                    bool closed = false;
                    while (pos_ + 1 < n_) {
                        if (d_[pos_] == '*' && d_[pos_ + 1] == '/') {
                            pos_ += 2;
                            closed = true;
                            break;
                        }
                        ++pos_;
                    }
                    if (!closed) return false;
                    continue;
                }
            }
            break;
        }
        return true;
    }

    Outcome value(uint32_t depth) {
        if (depth > opts_.limits.maxDepth) return Outcome::Invalid;
        if (!skipWs() || pos_ >= n_) return Outcome::Invalid;
        const char c = d_[pos_];
        if (c == '{') return object(depth + 1);
        if (c == '[') return array(depth + 1);
        if (c == '"') {
            uint64_t len = 0;
            return string(nullptr, len) ? Outcome::Ok : Outcome::Invalid;
        }
        if (c == 't') return literal("true");
        if (c == 'f') return literal("false");
        if (c == 'n') return literal("null");
        if (c == '-' || (c >= '0' && c <= '9')) return number();
        return Outcome::Invalid;
    }

    Outcome literal(std::string_view lit) noexcept {
        if (text_.substr(pos_, lit.size()) != lit) return Outcome::Invalid;
        pos_ += lit.size();
        return Outcome::Ok;
    }

    // JsonParser::parseString; `hash` (keys only) receives an FNV-1a hash of the decoded bytes.
    [[nodiscard]] bool string(uint64_t* hash, uint64_t& lenOut) {
        if (pos_ >= n_ || d_[pos_] != '"') return false;
        ++pos_;
        uint64_t len = 0;
        uint64_t h = 1469598103934665603ULL;
        const auto mix = [&h, hash](unsigned char b) noexcept {
            if (hash != nullptr) {
                h ^= b;
                h *= 1099511628211ULL;
            }
        };
        const uint64_t maxStr = opts_.limits.maxStringBytes;
        while (pos_ < n_) {
            if (hash == nullptr) {
                while (n_ - pos_ >= 8 && isPlainStringWord(d_ + pos_)) {
                    pos_ += 8;
                    len += 8;
                }
                if (pos_ >= n_) break;
            }
            const unsigned char c = static_cast<unsigned char>(d_[pos_++]);
            if (c == '"') {
                // Per-character limit checks of the tree parser, folded for the bulk-skipped run.
                if (len > maxStr || len > maxBudget_ - used_) return false;
                if (!reserve(len)) return false;
                lenOut = len;
                if (hash != nullptr) *hash = h;
                return true;
            }
            if (c < 0x20U) return false;
            if (c == '\\') {
                if (pos_ >= n_) return false;
                const char esc = d_[pos_++];
                unsigned char single = 0;
                switch (esc) {
                    case '"': single = '"'; break;
                    case '\\': single = '\\'; break;
                    case '/': single = '/'; break;
                    case 'b': single = '\b'; break;
                    case 'f': single = '\f'; break;
                    case 'n': single = '\n'; break;
                    case 'r': single = '\r'; break;
                    case 't': single = '\t'; break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!readHex4(text_, pos_, cp)) return false;
                        pos_ += 4;
                        if (cp >= 0xDC00U && cp <= 0xDFFFU) return false;
                        if (cp >= 0xD800U && cp <= 0xDBFFU) {
                            uint32_t low = 0;
                            if (pos_ + 6 > n_ || d_[pos_] != '\\' || d_[pos_ + 1] != 'u' ||
                                !readHex4(text_, pos_ + 2, low) || low < 0xDC00U || low > 0xDFFFU) {
                                return false;
                            }
                            pos_ += 6;
                            cp = 0x10000U + (((cp - 0xD800U) << 10U) | (low - 0xDC00U));
                        }
                        unsigned char buf[4];
                        const size_t k = encodeUtf8(cp, buf);
                        for (size_t i = 0; i < k; ++i) mix(buf[i]);
                        len += k;
                        break;
                    }
                    default:
                        return false;
                }
                if (esc != 'u') {
                    mix(single);
                    ++len;
                }
            } else if (c >= 0x80U) {
                const size_t seqStart = pos_ - 1;
                const size_t seqLen = utf8SequenceLengthAt(text_, seqStart);
                if (seqLen == 0) return false;
                for (size_t i = 0; i < seqLen; ++i) mix(static_cast<unsigned char>(d_[seqStart + i]));
                len += seqLen;
                pos_ = seqStart + seqLen;
            } else {
                mix(c);
                ++len;
            }
            if (len > maxStr || len > maxBudget_ - used_) return false;
        }
        return false;
    }

    Outcome number() {
        const size_t start = pos_;
        bool hasExponent = false;
        if (pos_ < n_ && d_[pos_] == '-') ++pos_;
        if (pos_ >= n_) return Outcome::Invalid;
        if (d_[pos_] == '0') {
            ++pos_;
        } else if (d_[pos_] >= '1' && d_[pos_] <= '9') {
            while (pos_ < n_ && d_[pos_] >= '0' && d_[pos_] <= '9') ++pos_;
        } else {
            return Outcome::Invalid;
        }
        bool isFloat = false;
        if (pos_ < n_ && d_[pos_] == '.') {
            isFloat = true;
            ++pos_;
            if (pos_ >= n_ || d_[pos_] < '0' || d_[pos_] > '9') return Outcome::Invalid;
            while (pos_ < n_ && d_[pos_] >= '0' && d_[pos_] <= '9') ++pos_;
        }
        if (pos_ < n_ && (d_[pos_] == 'e' || d_[pos_] == 'E')) {
            isFloat = true;
            hasExponent = true;
            ++pos_;
            if (pos_ < n_ && (d_[pos_] == '+' || d_[pos_] == '-')) ++pos_;
            if (pos_ >= n_ || d_[pos_] < '0' || d_[pos_] > '9') return Outcome::Invalid;
            while (pos_ < n_ && d_[pos_] >= '0' && d_[pos_] <= '9') ++pos_;
        }
        const std::string_view token = text_.substr(start, pos_ - start);
        // Without an exponent a literal of at most 300 characters is an integer that fits, or has
        // a finite double value that cannot underflow (|v| < 1e300 and v == 0 or |v| >= 1e-299).
        if (!hasExponent && token.size() <= 300) return Outcome::Ok;
        JsonValue tmp;
        return jsonNumberFromToken(token, isFloat, token.front() == '-', tmp) ? Outcome::Ok : Outcome::Invalid;
    }

    Outcome array(uint32_t depth) {
        const size_t start = pos_;
        ++pos_; // '['
        if (!skipWs()) return Outcome::Invalid;
        if (pos_ < n_ && d_[pos_] == ']') {
            ++pos_;
            return Outcome::Ok;
        }
        size_t count = 0;
        while (true) {
            if (count >= opts_.limits.maxSequenceElements) return Outcome::Invalid;
            const Outcome o = value(depth);
            if (o != Outcome::Ok) return o;
            if (!reserve(sizeof(JsonValue))) return Outcome::Invalid;
            ++count;
            if (!skipWs() || pos_ >= n_) return Outcome::Invalid;
            if (d_[pos_] == ']') {
                ++pos_;
                break;
            }
            if (d_[pos_] != ',') return Outcome::Invalid;
            ++pos_;
            if (!skipWs()) return Outcome::Invalid;
            if (opts_.allowTrailingCommas && pos_ < n_ && d_[pos_] == ']') {
                ++pos_;
                break;
            }
        }
        if (count >= kCountedArrayThreshold) {
            counts_.emplace_back(start, count);
        }
        return Outcome::Ok;
    }

    Outcome object(uint32_t depth) {
        ++pos_; // '{'
        if (!skipWs()) return Outcome::Invalid;
        if (pos_ < n_ && d_[pos_] == '}') {
            ++pos_;
            return Outcome::Ok;
        }
        if (frames_.size() <= depth) frames_.resize(static_cast<size_t>(depth) + 1);
        frames_[depth].clear();
        size_t count = 0;
        while (true) {
            // The tree parser counts unique keys here; without duplicates that is `count`.
            if (count >= opts_.limits.maxSequenceElements) return Outcome::Fallback;
            if (!skipWs()) return Outcome::Invalid;
            uint64_t keyHash = 0;
            uint64_t keyLen = 0;
            if (!string(&keyHash, keyLen)) return Outcome::Invalid;
            if (!skipWs() || pos_ >= n_ || d_[pos_] != ':') return Outcome::Invalid;
            ++pos_;
            const Outcome o = value(depth);
            if (o != Outcome::Ok) return o;
            if (keyLen > (std::numeric_limits<uint64_t>::max)() - sizeof(JsonValue) ||
                !reserve(sizeof(JsonValue) + keyLen)) {
                return Outcome::Invalid;
            }
            frames_[depth].push_back(keyHash);
            ++count;
            if (!skipWs() || pos_ >= n_) return Outcome::Invalid;
            if (d_[pos_] == '}') {
                ++pos_;
                break;
            }
            if (d_[pos_] != ',') return Outcome::Invalid;
            ++pos_;
            if (!skipWs()) return Outcome::Invalid;
            if (opts_.allowTrailingCommas && pos_ < n_ && d_[pos_] == '}') {
                ++pos_;
                break;
            }
        }
        // Duplicate keys (last one wins in the tree) are left to the tree path; equal hashes of
        // distinct keys only cost that fallback.
        std::vector<uint64_t>& hashes = frames_[depth];
        if (hashes.size() <= 16) {
            for (size_t i = 1; i < hashes.size(); ++i) {
                for (size_t j = 0; j < i; ++j) {
                    if (hashes[i] == hashes[j]) return Outcome::Fallback;
                }
            }
        } else {
            std::sort(hashes.begin(), hashes.end());
            if (std::adjacent_find(hashes.begin(), hashes.end()) != hashes.end()) return Outcome::Fallback;
        }
        return Outcome::Ok;
    }

    std::string_view text_;
    const char* d_ = nullptr;
    size_t n_ = 0;
    size_t pos_ = 0;
    const JsonReadOptions& opts_;
    uint64_t maxBudget_ = 0;
    uint64_t used_ = 0;
    std::vector<std::pair<size_t, size_t>>& counts_;
    std::vector<std::vector<uint64_t>> frames_; // key hashes of the open object at each depth
};

} // namespace

JsonReader::StreamPrepare JsonReader::sPrepare(std::string_view text) {
    sData_ = text.data();
    sSize_ = text.size();
    sPos_ = 0;
    sCounts_.clear();
    JsonValidator validator(text, options_, sCounts_);
    switch (validator.run()) {
        case JsonValidator::Outcome::Ok:
            std::sort(sCounts_.begin(), sCounts_.end());
            return StreamPrepare::Ready;
        case JsonValidator::Outcome::Fallback:
            return StreamPrepare::Fallback;
        case JsonValidator::Outcome::Invalid:
            break;
    }
    return StreamPrepare::Invalid;
}

void JsonReader::sSkipComment() noexcept {
    if (sPos_ + 1 < sSize_ && sData_[sPos_ + 1] == '/') {
        sPos_ += 2;
        while (sPos_ < sSize_ && sData_[sPos_] != '\n') ++sPos_;
        return;
    }
    if (sPos_ + 1 < sSize_ && sData_[sPos_ + 1] == '*') {
        sPos_ += 2;
        while (sPos_ + 1 < sSize_ && !(sData_[sPos_] == '*' && sData_[sPos_ + 1] == '/')) ++sPos_;
        sPos_ = sPos_ + 2 <= sSize_ ? sPos_ + 2 : sSize_;
        return;
    }
    ++sPos_; // not reached on validated text
}

namespace {

// Position just after the closing quote of the validated string starting at `p` (its '"').
[[nodiscard]] size_t skipValidatedString(const char* d, size_t p, size_t n) noexcept {
    ++p;
    for (;;) {
        while (n - p >= 8 && hasNoQuoteOrBackslash(d + p)) p += 8;
        const char c = d[p];
        if (c == '"') return p + 1;
        p += (c == '\\') ? 2 : 1;
    }
}

} // namespace

void JsonReader::sSkipValue() noexcept {
    const char* d = sData_;
    const size_t n = sSize_;
    size_t p = sPos_;
    char c = d[p];
    if (c == '"') {
        sPos_ = skipValidatedString(d, p, n);
        return;
    }
    if (c != '{' && c != '[') {
        // Number or literal.
        while (p < n) {
            c = d[p];
            if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c == '-' || c == '+' || c == '.' || c == 'E') {
                ++p;
            } else {
                break;
            }
        }
        sPos_ = p;
        return;
    }
    size_t depth = 0;
    while (p < n) {
        c = d[p];
        if (c == '"') {
            p = skipValidatedString(d, p, n);
        } else if (c == '{' || c == '[') {
            ++depth;
            ++p;
        } else if (c == '}' || c == ']') {
            ++p;
            if (--depth == 0) break;
        } else if (c == '/' && options_.allowComments) {
            sPos_ = p;
            sSkipComment();
            p = sPos_;
        } else {
            ++p;
        }
    }
    sPos_ = p;
}

std::string_view JsonReader::sString(std::string& scratch, bool* escaped) {
    const char* const d = sData_;
    const size_t n = sSize_;
    const size_t begin = sPos_ + 1;
    size_t p = begin;
    for (;;) {
        while (n - p >= 8 && hasNoQuoteOrBackslash(d + p)) p += 8;
        const char c = d[p];
        if (c == '"') {
            sPos_ = p + 1;
            if (escaped != nullptr) *escaped = false;
            return std::string_view(d + begin, p - begin);
        }
        if (c == '\\') break;
        ++p;
    }
    scratch.assign(d + begin, p - begin);
    const std::string_view text(d, n);
    for (;;) {
        const char c = d[p];
        if (c == '"') break;
        if (c != '\\') {
            size_t q = p + 1;
            while (d[q] != '"' && d[q] != '\\') ++q;
            scratch.append(d + p, q - p);
            p = q;
            continue;
        }
        const char esc = d[p + 1];
        p += 2;
        switch (esc) {
            case '"': scratch.push_back('"'); break;
            case '\\': scratch.push_back('\\'); break;
            case '/': scratch.push_back('/'); break;
            case 'b': scratch.push_back('\b'); break;
            case 'f': scratch.push_back('\f'); break;
            case 'n': scratch.push_back('\n'); break;
            case 'r': scratch.push_back('\r'); break;
            case 't': scratch.push_back('\t'); break;
            default: { // 'u'
                uint32_t cp = 0;
                (void)readHex4(text, p, cp);
                p += 4;
                if (cp >= 0xD800U && cp <= 0xDBFFU) {
                    uint32_t low = 0;
                    (void)readHex4(text, p + 2, low);
                    p += 6;
                    cp = 0x10000U + (((cp - 0xD800U) << 10U) | (low - 0xDC00U));
                }
                unsigned char buf[4];
                const size_t k = encodeUtf8(cp, buf);
                scratch.append(reinterpret_cast<const char*>(buf), k);
                break;
            }
        }
    }
    sPos_ = p + 1;
    if (escaped != nullptr) *escaped = true;
    return scratch;
}

void JsonReader::sNumber(JsonValue& out) {
    const char* d = sData_;
    const size_t n = sSize_;
    const size_t start = sPos_;
    size_t p = start;
    const bool negative = d[p] == '-';
    if (negative) ++p;
    while (p < n && d[p] >= '0' && d[p] <= '9') ++p;
    bool isFloat = false;
    if (p < n && d[p] == '.') {
        isFloat = true;
        ++p;
        while (p < n && d[p] >= '0' && d[p] <= '9') ++p;
    }
    if (p < n && (d[p] == 'e' || d[p] == 'E')) {
        isFloat = true;
        ++p;
        if (p < n && (d[p] == '+' || d[p] == '-')) ++p;
        while (p < n && d[p] >= '0' && d[p] <= '9') ++p;
    }
    sPos_ = p;
    if (!jsonNumberFromToken(std::string_view(d + start, p - start), isFloat, negative, out)) {
        out = JsonValue(); // not reached on validated text
    }
}

size_t JsonReader::sArrayCount() noexcept {
    const auto it = std::lower_bound(
        sCounts_.begin(), sCounts_.end(), sPos_, [](const std::pair<size_t, size_t>& e, size_t pos) {
            return e.first < pos;
        });
    if (it != sCounts_.end() && it->first == sPos_) {
        return it->second;
    }
    const size_t save = sPos_;
    size_t count = 0;
    if (sEnterContainer()) {
        do {
            sSkipValue();
            ++count;
        } while (sNextItem());
    }
    sPos_ = save;
    return count;
}

void JsonReader::sCollectMembers(SLevel& level) {
    if (!sEnterContainer()) return;
    do {
        SMember m;
        bool escaped = false;
        const std::string_view key = sString(sKeyScratch_, &escaped);
        if (escaped) {
            m.keyOffset = level.keys.size();
            m.keyInScratch = true;
            level.keys.append(key.data(), key.size());
        } else {
            m.keyOffset = static_cast<size_t>(key.data() - sData_);
        }
        m.keyLength = key.size();
        sSkipWs();
        ++sPos_; // ':'
        sSkipWs();
        m.valuePos = sPos_;
        sSkipValue();
        level.members.push_back(m);
    } while (sNextItem());
}

detail::JsonReadFieldTable::JsonReadFieldTable(void (*describe)(JsonReadFieldTable&)) {
    describe(*this);
}

detail::JsonReadFieldTable::~JsonReadFieldTable() {
    for (JsonMemberHolderBase* h : holders) {
        delete h;
    }
}

void detail::JsonReadFieldTable::addField(
    std::string name,
    std::vector<std::string> aliases,
    bool transient,
    ReadFn read,
    DefaultFn assignDefault,
    JsonMemberHolderBase* holder,
    JsonMemberHolderBase* defaultValue,
    bool memberBoundTwice) {
    holders.push_back(holder);
    if (defaultValue != nullptr) holders.push_back(defaultValue);
    if (memberBoundTwice || !aliases.empty() || name == "__type" || name == "__version") {
        dispatchable = false;
    }
    Field f;
    f.name = std::move(name);
    f.aliases = std::move(aliases);
    f.transient = transient;
    f.read = read;
    f.assignDefault = assignDefault;
    f.holder = holder;
    f.defaultValue = defaultValue;
    fields.push_back(std::move(f));
}

void detail::JsonReadFieldTable::finalize() {
    for (size_t i = 0; i < fields.size(); ++i) {
        sorted.emplace_back(fields[i].name, static_cast<uint32_t>(i));
    }
    std::sort(sorted.begin(), sorted.end(), [](const std::pair<std::string_view, uint32_t>& a, const std::pair<std::string_view, uint32_t>& b) {
        return a.first.compare(b.first) < 0;
    });
    for (size_t i = 1; i < sorted.size(); ++i) {
        if (sorted[i - 1].first == sorted[i].first) {
            dispatchable = false;
        }
    }
}

int64_t detail::JsonReadFieldTable::find(std::string_view key, size_t& hint) const noexcept {
    if (hint < sorted.size() && sorted[hint].first == key) {
        return static_cast<int64_t>(sorted[hint++].second);
    }
    const auto it = std::lower_bound(
        sorted.begin(), sorted.end(), key, [](const std::pair<std::string_view, uint32_t>& e, std::string_view k) {
            return e.first.compare(k) < 0;
        });
    if (it != sorted.end() && it->first == key) {
        hint = static_cast<size_t>(it - sorted.begin()) + 1;
        return static_cast<int64_t>(it->second);
    }
    return -1;
}

bool JsonReader::sReadStructInOrder(
    void* out,
    const detail::JsonReadFieldTable& table,
    TypeId typeId,
    SchemaVersion currentVersion) {
    const size_t fieldCount = table.fields.size();
    uint64_t foundMask = 0;
    std::vector<bool> foundWide;
    if (fieldCount > 64) foundWide.assign(fieldCount, false);
    size_t memberCount = 0;
    size_t hint = 0;
    bool ok = true;
    ++depth_;
    if (sEnterContainer()) {
        do {
            const std::string_view key = sMemberKey();
            if (key == "__type") {
                if (options_.limits.verifyRootTypeId) {
                    if (sPeek() != '"' || typeIdFromName(sString(sValScratch_)) != typeId) {
                        ok = false;
                        break;
                    }
                } else {
                    sSkipValue();
                }
                continue;
            }
            if (key == "__version") {
                SchemaVersion fileVersion = currentVersion;
                if (!sReadVersion(fileVersion)) {
                    ok = false;
                    break;
                }
                continue;
            }
            ++memberCount;
            const int64_t idx = table.find(key, hint);
            if (idx < 0 || table.fields[static_cast<size_t>(idx)].transient) {
                sSkipValue();
                continue;
            }
            const auto& field = table.fields[static_cast<size_t>(idx)];
            if (!field.read(*this, field.holder, out)) {
                ok = false;
                break;
            }
            if (fieldCount > 64) {
                foundWide[static_cast<size_t>(idx)] = true;
            } else {
                foundMask |= uint64_t{1} << static_cast<unsigned>(idx);
            }
        } while (sNextItem());
    }
    --depth_;
    if (!ok || memberCount > options_.limits.maxStructFields) return false;
    for (size_t i = 0; i < fieldCount; ++i) {
        const auto& field = table.fields[i];
        if (field.assignDefault == nullptr) continue;
        const bool found = fieldCount > 64 ? static_cast<bool>(foundWide[i]) : ((foundMask >> i) & 1U) != 0;
        if (field.transient || !found) {
            field.assignDefault(field.holder, field.defaultValue, out);
        }
    }
    return true;
}

bool JsonReader::sReadStructByLookup(
    void* out,
    const detail::JsonReadFieldTable& table,
    TypeId typeId,
    SchemaVersion currentVersion) {
    const size_t begin = sPos_;
    SLevelScope scope(*this);
    SLevel& level = scope.level();
    sCollectMembers(level);
    const size_t end = sPos_;
    const auto find = [&](std::string_view name) -> const SMember* {
        for (const SMember& m : level.members) {
            const std::string_view key = m.keyInScratch
                                             ? std::string_view(level.keys.data() + m.keyOffset, m.keyLength)
                                             : std::string_view(sData_ + m.keyOffset, m.keyLength);
            if (key == name) return &m;
        }
        return nullptr;
    };

    const SMember* typeMember = find("__type");
    if (options_.limits.verifyRootTypeId && typeMember != nullptr) {
        sPos_ = typeMember->valuePos;
        if (sPeek() != '"' || typeIdFromName(sString(sValScratch_)) != typeId) return false;
    }
    SchemaVersion fileVersion = currentVersion;
    const SMember* versionMember = find("__version");
    if (versionMember != nullptr) {
        sPos_ = versionMember->valuePos;
        if (!sReadVersion(fileVersion)) return false;
    }
    if (options_.migrations != nullptr && fileVersion != currentVersion) {
        const JsonValue* tree = sMaterialize(begin, end);
        if (tree == nullptr) return false;
        Status migSt = options_.migrations->executeJsonMigration(
            typeId, fileVersion, currentVersion, *this, tree, out);
        if (migSt.code != ErrorCode::MigrationNotFound) {
            sPos_ = end;
            return migSt.isOk();
        }
    }
    size_t memberCount = level.members.size();
    if (typeMember != nullptr) --memberCount;
    if (versionMember != nullptr) --memberCount;
    if (memberCount > options_.limits.maxStructFields) return false;

    ++depth_;
    for (const auto& field : table.fields) {
        if (field.transient) {
            if (field.assignDefault != nullptr) field.assignDefault(field.holder, field.defaultValue, out);
            continue;
        }
        const SMember* m = find(field.name);
        if (m == nullptr) {
            for (const auto& alias : field.aliases) {
                m = find(alias);
                if (m != nullptr) break;
            }
        }
        if (m != nullptr) {
            sPos_ = m->valuePos;
            if (!field.read(*this, field.holder, out)) {
                --depth_;
                return false;
            }
        } else if (field.assignDefault != nullptr) {
            field.assignDefault(field.holder, field.defaultValue, out);
        }
    }
    --depth_;
    sPos_ = end;
    return true;
}

JsonReader::FloatTag JsonReader::sFloatTag() {
    // Same rule as the tree reader: a "__float" member whose value is a string selects the tag
    // (an unknown tag is an error); anything else is not a number.
    FloatTag tag = FloatTag::None;
    bool valid = true;
    if (sEnterContainer()) {
        do {
            const std::string_view key = sMemberKey();
            if (key == "__float" && sPeek() == '"') {
                const std::string_view name = sString(sValScratch_);
                if (name == "NaN") {
                    tag = FloatTag::NaN;
                } else if (name == "Infinity") {
                    tag = FloatTag::Infinity;
                } else if (name == "-Infinity") {
                    tag = FloatTag::NegativeInfinity;
                } else {
                    valid = false;
                }
            } else {
                sSkipValue();
            }
        } while (sNextItem());
    }
    return valid ? tag : FloatTag::None;
}

const JsonValue* JsonReader::sMaterialize(size_t begin, size_t end) const noexcept {
    try {
        auto res = parseJson(std::string_view(sData_ + begin, end - begin), options_);
        if (!res) return nullptr;
        sTrees_.push_back(std::move(res).value());
        return &sTrees_.back();
    } catch (...) {
        return nullptr;
    }
}

} // namespace cykive
