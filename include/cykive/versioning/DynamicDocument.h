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

[[nodiscard]] constexpr bool isValidValueKind(uint8_t raw) noexcept {
    return raw <= static_cast<uint8_t>(ValueKind::PolymorphicPtr);
}

// Whether a schema ValueKind hint can describe a value encoded with WireType `wt`
// (mirrors valueKindOf<T>() / wireTypeOf<T>()). ValueKind::Null means "no hint".
[[nodiscard]] constexpr bool isValueKindCompatible(ValueKind kind, WireType wt) noexcept {
    switch (kind) {
        case ValueKind::Null:
            return true;
        case ValueKind::Bool:
        case ValueKind::UInt8:
        case ValueKind::UInt16:
        case ValueKind::UInt32:
        case ValueKind::UInt64:
            return wt == WireType::VarIntUnsigned;
        case ValueKind::Int8:
        case ValueKind::Int16:
        case ValueKind::Int32:
        case ValueKind::Int64:
            return wt == WireType::VarIntSigned;
        case ValueKind::Enum:
            return wt == WireType::VarIntSigned || wt == WireType::VarIntUnsigned;
        case ValueKind::Float32:
            return wt == WireType::Fixed32;
        case ValueKind::Float64:
            return wt == WireType::Fixed64;
        case ValueKind::String:
        case ValueKind::Bytes:
            return wt == WireType::Bytes;
        case ValueKind::Struct:
            return wt == WireType::Struct;
        case ValueKind::Sequence:
            return wt == WireType::Sequence || wt == WireType::BulkPodArray;
        case ValueKind::Map:
            return wt == WireType::Map;
        case ValueKind::Optional:
            return wt == WireType::Optional;
        case ValueKind::Variant:
        case ValueKind::PolymorphicPtr:
            return wt == WireType::Variant;
    }
    return false;
}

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

    // Nodes (and their shared_ptr control blocks) are allocated from blocks owned by the decoded
    // tree, not one heap allocation each. Nodes stay ordinary std::shared_ptr<DynamicNode>: they
    // can be copied, replaced by user-created nodes or kept after the document is destroyed (a
    // kept node keeps those blocks alive until it is released).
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
