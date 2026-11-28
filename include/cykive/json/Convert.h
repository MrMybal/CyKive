#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "cykive/binary/BinaryReader.h"
#include "cykive/binary/BinaryWriter.h"
#include "cykive/core/Status.h"
#include "cykive/json/JsonReader.h"
#include "cykive/json/JsonWriter.h"
#include "cykive/versioning/DynamicDocument.h"

namespace cykive {

// Typed lossless conversion .cykive <-> JSON when C++ TypeSchema<T> is available.
template <HasTypeSchema T>
[[nodiscard]] Result<std::string> convertBinaryToJson(
    std::span<const uint8_t> binaryBytes,
    const ReadOptions& readOpts = {},
    const JsonWriteOptions& jsonOpts = {}) {
    auto objRes = BinaryReader::readDocument<T>(binaryBytes, readOpts);
    if (!objRes) return objRes.status();
    return JsonWriter::writeToString(objRes.value(), jsonOpts);
}

template <HasTypeSchema T>
[[nodiscard]] Result<std::vector<uint8_t>> convertJsonToBinary(
    std::string_view jsonText,
    const JsonReadOptions& jsonOpts = {},
    const WriteOptions& writeOpts = {}) {
    auto objRes = JsonReader::readFromString<T>(jsonText, jsonOpts);
    if (!objRes) return objRes.status();
    return BinaryWriter::writeDocument(objRes.value(), writeOpts);
}

// Schema-agnostic lossless conversion via DynamicDocument (works without C++ structs, used by cykive_cli).
[[nodiscard]] Result<JsonValue> dynamicDocumentToJsonValue(const DynamicDocument& doc);
[[nodiscard]] Result<DynamicDocument> jsonValueToDynamicDocument(
    const JsonValue& json,
    const ReadLimits& limits = {});

[[nodiscard]] Result<std::string> convertDynamicBinaryToJson(
    std::span<const uint8_t> binaryBytes,
    const ReadOptions& readOpts = {},
    const JsonWriteOptions& jsonOpts = {});

[[nodiscard]] Result<std::vector<uint8_t>> convertDynamicJsonToBinary(
    std::string_view jsonText,
    const JsonReadOptions& jsonOpts = {},
    const WriteOptions& writeOpts = {});

} // namespace cykive
