#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <variant>
#include <vector>

#include "cykive/binary/WireFormat.h"
#include "cykive/core/Status.h"
#include "cykive/core/Types.h"
#include "cykive/versioning/SchemaTable.h"

namespace cykive {

struct DynamicNode;

struct DynamicField {
    FieldId id = kInvalidFieldId;
    std::string name; // Resolved from SchemaTable if present, else "#<id>"
    std::shared_ptr<DynamicNode> value;
};

struct DynamicStructData {
    TypeId typeId = kInvalidTypeId;
    std::string typeName;
    SchemaVersion schemaVersion = 1;
    std::vector<DynamicField> fields;

    [[nodiscard]] const DynamicField* findField(std::string_view name) const noexcept;
    [[nodiscard]] const DynamicField* findFieldById(FieldId id) const noexcept;
};

struct DynamicSequenceData {
    WireType elemWireType = WireType::Null;
    std::vector<std::shared_ptr<DynamicNode>> elements;
};

struct DynamicBulkPodData {
    BulkPodKind kind = BulkPodKind::U8;
    uint64_t count = 0;
    std::vector<uint8_t> rawLittleEndianBytes;
};

struct DynamicMapEntry {
    std::shared_ptr<DynamicNode> key;
    std::shared_ptr<DynamicNode> value;
};

struct DynamicMapData {
    WireType keyWireType = WireType::Null;
    WireType valWireType = WireType::Null;
    std::vector<DynamicMapEntry> entries;
};

struct DynamicOptionalData {
    bool hasValue = false;
    WireType innerWireType = WireType::Null;
    std::shared_ptr<DynamicNode> value;
};

struct DynamicVariantData {
    TypeId concreteTypeId = kInvalidTypeId;
    std::string concreteTypeName;
    WireType innerWireType = WireType::Null;
    std::shared_ptr<DynamicNode> value;
};

struct DynamicNode {
    WireType wireType = WireType::Null;
    ValueKind valueKindHint = ValueKind::Null;
    std::variant<
        std::monostate,
        uint64_t,
        int64_t,
        float,
        double,
        std::vector<uint8_t>,
        DynamicStructData,
        DynamicSequenceData,
        DynamicBulkPodData,
        DynamicMapData,
        DynamicOptionalData,
        DynamicVariantData>
        payload;

    [[nodiscard]] std::string asUtf8String() const;
    [[nodiscard]] std::string formatShort() const;
};

struct DiffEntry {
    enum class Kind : uint8_t {
        Added,
        Removed,
        Modified
    };

    Kind kind = Kind::Modified;
    std::string path;
    std::string oldValue;
    std::string newValue;
};

struct DynamicDocument {
    FileHeader header{};
    SchemaTable schema{};
    std::shared_ptr<DynamicNode> root;

    [[nodiscard]] static Result<DynamicDocument> readFromBytes(
        std::span<const uint8_t> fileBytes,
        const ReadOptions& opts = {});

    [[nodiscard]] Result<std::vector<uint8_t>> writeToBytes(
        const WriteOptions& opts = {}) const;

    [[nodiscard]] static std::vector<DiffEntry> diff(
        const DynamicDocument& a,
        const DynamicDocument& b);

    [[nodiscard]] std::string dumpSummary() const;
};

} // namespace cykive
