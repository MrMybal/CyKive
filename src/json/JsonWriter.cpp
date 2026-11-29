#include "cykive/json/JsonWriter.h"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace cykive {

std::string encodeBase64(const uint8_t* data, size_t size) {
    static constexpr char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((size + 2) / 3) * 4);
    size_t i = 0;
    while (i + 3 <= size) {
        const uint32_t v = (static_cast<uint32_t>(data[i]) << 16U) |
                           (static_cast<uint32_t>(data[i + 1]) << 8U) |
                           static_cast<uint32_t>(data[i + 2]);
        out.push_back(kAlphabet[(v >> 18U) & 0x3FU]);
        out.push_back(kAlphabet[(v >> 12U) & 0x3FU]);
        out.push_back(kAlphabet[(v >> 6U) & 0x3FU]);
        out.push_back(kAlphabet[v & 0x3FU]);
        i += 3;
    }
    const size_t rem = size - i;
    if (rem == 1) {
        const uint32_t v = static_cast<uint32_t>(data[i]) << 16U;
        out.push_back(kAlphabet[(v >> 18U) & 0x3FU]);
        out.push_back(kAlphabet[(v >> 12U) & 0x3FU]);
        out.push_back('=');
        out.push_back('=');
    } else if (rem == 2) {
        const uint32_t v = (static_cast<uint32_t>(data[i]) << 16U) |
                           (static_cast<uint32_t>(data[i + 1]) << 8U);
        out.push_back(kAlphabet[(v >> 18U) & 0x3FU]);
        out.push_back(kAlphabet[(v >> 12U) & 0x3FU]);
        out.push_back(kAlphabet[(v >> 6U) & 0x3FU]);
        out.push_back('=');
    }
    return out;
}

Result<std::vector<uint8_t>> decodeBase64(std::string_view encoded) {
    static constexpr auto buildTable = []() {
        std::array<int8_t, 256> t{};
        t.fill(-1);
        for (int i = 0; i < 26; ++i) t[static_cast<size_t>('A' + i)] = static_cast<int8_t>(i);
        for (int i = 0; i < 26; ++i) t[static_cast<size_t>('a' + i)] = static_cast<int8_t>(26 + i);
        for (int i = 0; i < 10; ++i) t[static_cast<size_t>('0' + i)] = static_cast<int8_t>(52 + i);
        t[static_cast<size_t>('+')] = 62;
        t[static_cast<size_t>('/')] = 63;
        return t;
    };
    static constexpr std::array<int8_t, 256> kTable = buildTable();

    if (encoded.empty()) {
        return std::vector<uint8_t>{};
    }
    if (encoded.size() % 4 != 0) {
        return Status::error(ErrorCode::InvalidFormat, "Invalid Base64 length");
    }

    std::vector<uint8_t> out;
    out.reserve((encoded.size() / 4) * 3);
    for (size_t i = 0; i < encoded.size(); i += 4) {
        const uint8_t c0 = static_cast<uint8_t>(encoded[i]);
        const uint8_t c1 = static_cast<uint8_t>(encoded[i + 1]);
        const uint8_t c2 = static_cast<uint8_t>(encoded[i + 2]);
        const uint8_t c3 = static_cast<uint8_t>(encoded[i + 3]);
        const int8_t v0 = kTable[c0];
        const int8_t v1 = kTable[c1];
        if (v0 < 0 || v1 < 0) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid Base64 character");
        }
        const bool pad2 = (c2 == '=');
        const bool pad3 = (c3 == '=');
        const int8_t v2 = pad2 ? 0 : kTable[c2];
        const int8_t v3 = pad3 ? 0 : kTable[c3];
        if (v2 < 0 || v3 < 0 || (pad2 && !pad3)) {
            return Status::error(ErrorCode::InvalidFormat, "Invalid Base64 padding");
        }
        const uint32_t triple = (static_cast<uint32_t>(v0) << 18U) |
                                (static_cast<uint32_t>(v1) << 12U) |
                                (static_cast<uint32_t>(v2) << 6U) |
                                static_cast<uint32_t>(v3);
        out.push_back(static_cast<uint8_t>((triple >> 16U) & 0xFFU));
        if (!pad2) out.push_back(static_cast<uint8_t>((triple >> 8U) & 0xFFU));
        if (!pad3) out.push_back(static_cast<uint8_t>(triple & 0xFFU));
    }
    return out;
}

size_t utf8SequenceLengthAt(std::string_view sv, size_t i) noexcept {
    const auto byteAt = [&](size_t k) noexcept { return static_cast<unsigned char>(sv[k]); };
    const unsigned char c0 = byteAt(i);
    if (c0 < 0x80U) {
        return 1;
    }
    size_t len = 0;
    unsigned char lo = 0x80U;
    unsigned char hi = 0xBFU;
    if (c0 >= 0xC2U && c0 <= 0xDFU) {
        len = 2;
    } else if (c0 == 0xE0U) {
        len = 3;
        lo = 0xA0U; // reject overlong
    } else if ((c0 >= 0xE1U && c0 <= 0xECU) || c0 == 0xEEU || c0 == 0xEFU) {
        len = 3;
    } else if (c0 == 0xEDU) {
        len = 3;
        hi = 0x9FU; // reject UTF-16 surrogates U+D800..U+DFFF
    } else if (c0 == 0xF0U) {
        len = 4;
        lo = 0x90U; // reject overlong
    } else if (c0 >= 0xF1U && c0 <= 0xF3U) {
        len = 4;
    } else if (c0 == 0xF4U) {
        len = 4;
        hi = 0x8FU; // reject > U+10FFFF
    } else {
        return 0; // 0x80..0xC1 (continuation / overlong lead) and 0xF5..0xFF
    }
    if (len > sv.size() - i) {
        return 0;
    }
    const unsigned char c1 = byteAt(i + 1);
    if (c1 < lo || c1 > hi) {
        return 0;
    }
    for (size_t k = 2; k < len; ++k) {
        const unsigned char ck = byteAt(i + k);
        if (ck < 0x80U || ck > 0xBFU) {
            return 0;
        }
    }
    return len;
}

namespace {

// Escapes a string for JSON output. Ill-formed UTF-8 can never be emitted as JSON text; typed
// writers reject it beforehand (JsonWriter::writeValue), and this low-level formatter replaces
// each ill-formed byte with U+FFFD so formatJson always produces valid UTF-8 JSON.
void appendEscapedString(std::string& out, std::string_view sv) {
    out.push_back('"');
    for (size_t i = 0; i < sv.size();) {
        const unsigned char c = static_cast<unsigned char>(sv[i]);
        if (c >= 0x80U) {
            const size_t len = utf8SequenceLengthAt(sv, i);
            if (len == 0) {
                out.append("\xEF\xBF\xBD"); // U+FFFD replacement character
                ++i;
            } else {
                out.append(sv.substr(i, len));
                i += len;
            }
            continue;
        }
        ++i;
        switch (c) {
            case '"': out.append("\\\""); break;
            case '\\': out.append("\\\\"); break;
            case '\b': out.append("\\b"); break;
            case '\f': out.append("\\f"); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default:
                if (c < 0x20) {
                    char buf[7];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out.append(buf);
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

void appendNumberDouble(std::string& out, double v) {
    if (!std::isfinite(v)) {
        out.append("null");
        return;
    }
    char buf[64];
    auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), v);
    if (ec == std::errc{}) {
        std::string_view sv(buf, static_cast<size_t>(ptr - buf));
        out.append(sv);
        // Ensure floating-point numbers retain a decimal point if there is no '.' or 'e'/'E'.
        if (sv.find('.') == std::string_view::npos &&
            sv.find('e') == std::string_view::npos &&
            sv.find('E') == std::string_view::npos) {
            out.append(".0");
        }
    } else {
        out.append("0.0");
    }
}

void appendIndent(std::string& out, int depth, const JsonWriteOptions& opts) {
    if (!opts.pretty) return;
    out.append(static_cast<size_t>(depth * opts.indentSpaces), ' ');
}

void formatValueImpl(const JsonValue& val, int depth, const JsonWriteOptions& opts, std::string& out) {
    if (val.isNull()) {
        out.append("null");
    } else if (const auto* b = std::get_if<bool>(&val.data)) {
        out.append(*b ? "true" : "false");
    } else if (const auto* i = std::get_if<int64_t>(&val.data)) {
        char buf[32];
        auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), *i);
        if (ec == std::errc{}) out.append(buf, static_cast<size_t>(ptr - buf));
    } else if (const auto* u = std::get_if<uint64_t>(&val.data)) {
        char buf[32];
        auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), *u);
        if (ec == std::errc{}) out.append(buf, static_cast<size_t>(ptr - buf));
    } else if (const auto* d = std::get_if<double>(&val.data)) {
        appendNumberDouble(out, *d);
    } else if (const auto* s = std::get_if<std::string>(&val.data)) {
        appendEscapedString(out, *s);
    } else if (const auto* arr = std::get_if<JsonArray>(&val.data)) {
        if (arr->empty()) {
            out.append("[]");
            return;
        }
        out.push_back('[');
        if (opts.pretty) out.push_back('\n');
        for (size_t idx = 0; idx < arr->size(); ++idx) {
            appendIndent(out, depth + 1, opts);
            formatValueImpl((*arr)[idx], depth + 1, opts, out);
            if (idx + 1 < arr->size()) out.push_back(',');
            if (opts.pretty) out.push_back('\n');
        }
        appendIndent(out, depth, opts);
        out.push_back(']');
    } else if (const auto* obj = std::get_if<JsonObject>(&val.data)) {
        if (obj->empty()) {
            out.append("{}");
            return;
        }
        out.push_back('{');
        if (opts.pretty) out.push_back('\n');
        size_t idx = 0;
        const size_t total = obj->size();
        for (const auto& [k, v] : *obj) {
            appendIndent(out, depth + 1, opts);
            appendEscapedString(out, k);
            out.append(opts.pretty ? ": " : ":");
            formatValueImpl(v, depth + 1, opts, out);
            if (idx + 1 < total) out.push_back(',');
            if (opts.pretty) out.push_back('\n');
            ++idx;
        }
        appendIndent(out, depth, opts);
        out.push_back('}');
    }
}

} // namespace

bool isValidUtf8(std::string_view text) noexcept {
    const size_t n = text.size();
    for (size_t i = 0; i < n;) {
        // ASCII fast path: 8 bytes at a time while no byte has its high bit set.
        while (n - i >= 8) {
            uint64_t word = 0;
            std::memcpy(&word, text.data() + i, sizeof word);
            if ((word & 0x8080808080808080ULL) != 0) {
                break;
            }
            i += 8;
        }
        if (i >= n) {
            break;
        }
        if (static_cast<unsigned char>(text[i]) < 0x80U) {
            ++i;
            continue;
        }
        const size_t len = utf8SequenceLengthAt(text, i);
        if (len == 0) {
            return false;
        }
        i += len;
    }
    return true;
}

std::string JsonWriter::formatJson(const JsonValue& value, const JsonWriteOptions& options) {
    std::string out;
    out.reserve(256);
    formatValueImpl(value, 0, options, out);
    if (options.pretty) {
        out.push_back('\n');
    }
    return out;
}

} // namespace cykive
