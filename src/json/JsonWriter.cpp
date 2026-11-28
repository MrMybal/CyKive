#include "cykive/json/JsonWriter.h"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>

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

namespace {

void appendEscapedString(std::string& out, std::string_view sv) {
    out.push_back('"');
    for (char ch : sv) {
        const unsigned char c = static_cast<unsigned char>(ch);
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
