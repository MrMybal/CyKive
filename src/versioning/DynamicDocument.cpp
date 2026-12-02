#include "cykive/versioning/DynamicDocument.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <limits>
#include <map>
#include <new>
#include <sstream>

#include "cykive/binary/BinaryReader.h"
#include "cykive/binary/BinaryWriter.h"
#include "cykive/binary/Compression.h"
#include "cykive/core/Endian.h"
#include "cykive/core/Hash.h"

namespace cykive {

const DynamicField* DynamicStructData::findField(std::string_view name) const noexcept {
    for (const auto& f : fields) {
        if (f.name == name) {
            return &f;
        }
    }
    return nullptr;
}

const DynamicField* DynamicStructData::findFieldById(FieldId id) const noexcept {
    for (const auto& f : fields) {
        if (f.id == id) {
            return &f;
        }
    }
    return nullptr;
}

std::string DynamicNode::asUtf8String() const {
    if (const auto* bytes = std::get_if<std::vector<uint8_t>>(&payload)) {
        return std::string(reinterpret_cast<const char*>(bytes->data()), bytes->size());
    }
    return {};
}

std::string DynamicNode::formatShort() const {
    switch (wireType) {
        case WireType::Null:
            return "null";
        case WireType::VarIntUnsigned: {
            const uint64_t v = std::get<uint64_t>(payload);
            if (valueKindHint == ValueKind::Bool) {
                return v != 0 ? "true" : "false";
            }
            return std::to_string(v);
        }
        case WireType::VarIntSigned:
            return std::to_string(std::get<int64_t>(payload));
        case WireType::Fixed32: {
            std::ostringstream oss;
            oss << std::setprecision(9) << std::get<float>(payload);
            return oss.str();
        }
        case WireType::Fixed64: {
            std::ostringstream oss;
            oss << std::setprecision(17) << std::get<double>(payload);
            return oss.str();
        }
        case WireType::Bytes: {
            const auto& b = std::get<std::vector<uint8_t>>(payload);
            if (valueKindHint == ValueKind::String) {
                return "\"" + std::string(reinterpret_cast<const char*>(b.data()), b.size()) + "\"";
            }
            // Check printable ASCII heuristic when no schema hint is present.
            bool printable = !b.empty();
            for (uint8_t c : b) {
                if (c < 0x20 || c > 0x7E) {
                    printable = false;
                    break;
                }
            }
            if (printable) {
                return "\"" + std::string(reinterpret_cast<const char*>(b.data()), b.size()) + "\"";
            }
            return "<bytes:" + std::to_string(b.size()) + ">";
        }
        case WireType::Struct: {
            const auto& s = std::get<DynamicStructData>(payload);
            return "<struct " + (s.typeName.empty() ? std::to_string(s.typeId) : s.typeName) +
                   " v" + std::to_string(s.schemaVersion) + " (" +
                   std::to_string(s.fields.size()) + " fields)>";
        }
        case WireType::Sequence: {
            const auto& seq = std::get<DynamicSequenceData>(payload);
            return "<seq[" + std::to_string(seq.elements.size()) + "]>";
        }
        case WireType::BulkPodArray: {
            const auto& bp = std::get<DynamicBulkPodData>(payload);
            return "<bulk[" + std::to_string(bp.count) + "]>";
        }
        case WireType::Map: {
            const auto& m = std::get<DynamicMapData>(payload);
            return "<map{" + std::to_string(m.entries.size()) + "}>";
        }
        case WireType::Optional: {
            const auto& o = std::get<DynamicOptionalData>(payload);
            return o.hasValue && o.value ? o.value->formatShort() : "null";
        }
        case WireType::Variant: {
            const auto& v = std::get<DynamicVariantData>(payload);
            if (v.concreteTypeId == kInvalidTypeId || !v.value) {
                return "null";
            }
            return "<variant:" + (v.concreteTypeName.empty()
                                      ? std::to_string(v.concreteTypeId)
                                      : v.concreteTypeName) +
                   ">";
        }
    }
    return "<unknown>";
}

namespace {

// A struct may contain each FieldId at most once (O(n log n), no per-struct 64K table).
Status rejectDuplicateFieldIds(const std::vector<DynamicField>& fields) {
    if (fields.size() < 2) {
        return Status::ok();
    }
    if (fields.size() <= 32) {
        // Typical structs: quadratic scan, no allocation.
        for (size_t i = 1; i < fields.size(); ++i) {
            for (size_t j = 0; j < i; ++j) {
                if (fields[i].id == fields[j].id) {
                    return Status::error(ErrorCode::InvalidFormat, "Duplicate FieldId in DynamicStruct");
                }
            }
        }
        return Status::ok();
    }
    std::vector<FieldId> ids;
    ids.reserve(fields.size());
    for (const auto& f : fields) {
        ids.push_back(f.id);
    }
    std::sort(ids.begin(), ids.end());
    if (std::adjacent_find(ids.begin(), ids.end()) != ids.end()) {
        return Status::error(ErrorCode::InvalidFormat, "Duplicate FieldId in DynamicStruct");
    }
    return Status::ok();
}

// Checks that `node.payload` holds the alternative implied by `node.wireType` and that children
// use the wire types their container declares. Without this, writeDynamicNode would either throw
// std::bad_variant_access or emit a container header that contradicts its elements, producing a
// file typed readers decode with the wrong layout.
Status validateDynamicNodeShape(const DynamicNode& node) {
    const auto mismatch = [] {
        return Status::error(ErrorCode::InvalidFormat, "DynamicNode payload does not match its wire type");
    };
    const auto childMismatch = [](const char* what) {
        return Status::error(
            ErrorCode::InvalidFormat,
            std::string("DynamicNode ") + what + " is missing or does not match the declared wire type");
    };
    if (!isValueKindCompatible(node.valueKindHint, node.wireType)) {
        return Status::error(ErrorCode::InvalidFormat, "DynamicNode ValueKind hint is inconsistent with its wire type");
    }
    switch (node.wireType) {
        case WireType::Null:
            return Status::ok();
        case WireType::VarIntUnsigned:
            return std::holds_alternative<uint64_t>(node.payload) ? Status::ok() : mismatch();
        case WireType::VarIntSigned:
            return std::holds_alternative<int64_t>(node.payload) ? Status::ok() : mismatch();
        case WireType::Fixed32:
            return std::holds_alternative<float>(node.payload) ? Status::ok() : mismatch();
        case WireType::Fixed64:
            return std::holds_alternative<double>(node.payload) ? Status::ok() : mismatch();
        case WireType::Bytes:
            return std::holds_alternative<std::vector<uint8_t>>(node.payload) ? Status::ok() : mismatch();
        case WireType::Struct: {
            const auto* sd = std::get_if<DynamicStructData>(&node.payload);
            if (sd == nullptr) return mismatch();
            for (const auto& f : sd->fields) {
                if (f.id == kInvalidFieldId || !f.value) return childMismatch("struct field");
            }
            return rejectDuplicateFieldIds(sd->fields);
        }
        case WireType::Sequence: {
            const auto* seq = std::get_if<DynamicSequenceData>(&node.payload);
            if (seq == nullptr) return mismatch();
            for (const auto& e : seq->elements) {
                if (!e || e->wireType != seq->elemWireType) return childMismatch("sequence element");
            }
            return Status::ok();
        }
        case WireType::BulkPodArray: {
            const auto* bp = std::get_if<DynamicBulkPodData>(&node.payload);
            if (bp == nullptr || !isValidBulkPodKind(static_cast<uint8_t>(bp->kind))) return mismatch();
            uint64_t expected = 0;
            if (!AllocationBudget::multiplyChecked(bp->count, bulkPodElementSize(bp->kind), expected) ||
                expected != static_cast<uint64_t>(bp->rawLittleEndianBytes.size())) {
                return Status::error(ErrorCode::InvalidFormat, "DynamicBulkPod byte length does not match count");
            }
            return Status::ok();
        }
        case WireType::Map: {
            const auto* md = std::get_if<DynamicMapData>(&node.payload);
            if (md == nullptr) return mismatch();
            for (const auto& kv : md->entries) {
                if (!kv.key || kv.key->wireType != md->keyWireType) return childMismatch("map key");
                if (!kv.value || kv.value->wireType != md->valWireType) return childMismatch("map value");
            }
            return Status::ok();
        }
        case WireType::Optional: {
            const auto* od = std::get_if<DynamicOptionalData>(&node.payload);
            if (od == nullptr) return mismatch();
            if (od->hasValue && (!od->value || od->value->wireType != od->innerWireType)) {
                return childMismatch("optional value");
            }
            return Status::ok();
        }
        case WireType::Variant: {
            const auto* vd = std::get_if<DynamicVariantData>(&node.payload);
            if (vd == nullptr) return mismatch();
            if (vd->concreteTypeId != kInvalidTypeId &&
                (!vd->value || vd->value->wireType != vd->innerWireType)) {
                return childMismatch("variant value");
            }
            return Status::ok();
        }
    }
    return Status::error(ErrorCode::InvalidFormat, "Unsupported WireType in DynamicNode");
}

// Bump allocator backing the DynamicNodes of one readFromBytes call. Each node is created with
// std::allocate_shared, so node and shared_ptr control block live in one pool slot and creating a
// node performs no heap allocation (chunks are allocated geometrically). Every slot holds a
// reference on the pool, released when its control block is freed: the chunks are returned to
// the heap once the last node of the document is gone, from whichever thread drops it. A node
// kept alive past its document keeps the whole pool alive.
class DynamicNodePool {
public:
    DynamicNodePool() = default;
    DynamicNodePool(const DynamicNodePool&) = delete;
    DynamicNodePool& operator=(const DynamicNodePool&) = delete;

    [[nodiscard]] void* allocate(size_t bytes, size_t align) {
        uintptr_t p = (reinterpret_cast<uintptr_t>(cur_) + (align - 1)) & ~static_cast<uintptr_t>(align - 1);
        if (head_ == nullptr || p + bytes > reinterpret_cast<uintptr_t>(end_)) {
            addChunk(bytes + align);
            p = (reinterpret_cast<uintptr_t>(cur_) + (align - 1)) & ~static_cast<uintptr_t>(align - 1);
        }
        cur_ = reinterpret_cast<unsigned char*>(p + bytes);
        refs_.fetch_add(1, std::memory_order_relaxed);
        return reinterpret_cast<void*>(p);
    }

    void release() noexcept {
        if (refs_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            delete this;
        }
    }

private:
    struct alignas(std::max_align_t) Chunk {
        Chunk* next = nullptr;
    };

    ~DynamicNodePool() {
        while (head_ != nullptr) {
            Chunk* next = head_->next;
            head_->~Chunk();
            ::operator delete(static_cast<void*>(head_));
            head_ = next;
        }
    }

    void addChunk(size_t minBytes) {
        const size_t dataBytes = minBytes > nextChunkBytes_ ? minBytes : nextChunkBytes_;
        void* raw = ::operator new(sizeof(Chunk) + dataBytes);
        Chunk* chunk = ::new (raw) Chunk{};
        chunk->next = head_;
        head_ = chunk;
        cur_ = reinterpret_cast<unsigned char*>(chunk) + sizeof(Chunk);
        end_ = cur_ + dataBytes;
        if (nextChunkBytes_ < kMaxChunkBytes) nextChunkBytes_ *= 2;
    }

    static constexpr size_t kMaxChunkBytes = 1024 * 1024;
    Chunk* head_ = nullptr;
    unsigned char* cur_ = nullptr;
    unsigned char* end_ = nullptr;
    size_t nextChunkBytes_ = 16 * 1024;
    std::atomic<size_t> refs_{1}; // the reading call's reference + one per live slot
};

template <typename T>
class DynamicPoolAllocator {
public:
    using value_type = T;

    explicit DynamicPoolAllocator(DynamicNodePool* pool) noexcept : pool_(pool) {}
    template <typename U>
    DynamicPoolAllocator(const DynamicPoolAllocator<U>& other) noexcept : pool_(other.pool()) {}

    [[nodiscard]] T* allocate(size_t n) {
        if (n > (std::numeric_limits<size_t>::max)() / sizeof(T)) {
            throw std::bad_array_new_length();
        }
        return static_cast<T*>(pool_->allocate(n * sizeof(T), alignof(T)));
    }
    void deallocate(T*, size_t) noexcept { pool_->release(); }

    [[nodiscard]] DynamicNodePool* pool() const noexcept { return pool_; }
    template <typename U>
    [[nodiscard]] bool operator==(const DynamicPoolAllocator<U>& other) const noexcept {
        return pool_ == other.pool();
    }

private:
    DynamicNodePool* pool_;
};

// Holds the reading call's reference on a pool.
class DynamicPoolRef {
public:
    DynamicPoolRef() : pool_(new DynamicNodePool()) {}
    ~DynamicPoolRef() { pool_->release(); }
    DynamicPoolRef(const DynamicPoolRef&) = delete;
    DynamicPoolRef& operator=(const DynamicPoolRef&) = delete;
    [[nodiscard]] DynamicNodePool* get() const noexcept { return pool_; }

private:
    DynamicNodePool* pool_;
};

// Fast mode: pooled nodes and no FieldPath bookkeeping. Reference mode (make_shared, FieldPath
// segments) is the original decoder; readFromBytes re-runs it when the fast pass fails, so the
// reported Status (code, message, path) is unchanged.
template <bool kFast>
struct DynamicNodeFactory {
    DynamicNodePool* pool = nullptr;

    [[nodiscard]] std::shared_ptr<DynamicNode> make() const {
        if constexpr (kFast) {
            return std::allocate_shared<DynamicNode>(DynamicPoolAllocator<DynamicNode>(pool));
        } else {
            return std::make_shared<DynamicNode>();
        }
    }
};

template <bool kFast>
Result<std::shared_ptr<DynamicNode>> readDynamicNode(
    BinaryReader& reader,
    WireType wt,
    const SchemaTable& schema,
    TypeId typeIdHint,
    ValueKind kindHint,
    const DynamicNodeFactory<kFast>& factory) {
    Status budgetSt = reader.budget().tryReserve(sizeof(DynamicNode), reader.fieldPath());
    if (!budgetSt) return budgetSt;

    auto node = factory.make();
    node->wireType = wt;
    // A schema hint that cannot describe this wire type (corrupt or mismatched embedded schema)
    // is dropped rather than trusted: it only drives presentation (string vs bytes, bool).
    node->valueKindHint = isValueKindCompatible(kindHint, wt) ? kindHint : ValueKind::Null;

    switch (wt) {
        case WireType::Null:
            node->payload = std::monostate{};
            return node;

        case WireType::VarIntUnsigned: {
            uint64_t v = 0;
            Status st = reader.readVarUIntValue(v);
            if (!st) return st;
            node->payload = v;
            return node;
        }

        case WireType::VarIntSigned: {
            int64_t v = 0;
            Status st = reader.readVarSIntValue(v);
            if (!st) return st;
            node->payload = v;
            return node;
        }

        case WireType::Fixed32: {
            uint32_t bits = 0;
            Status st = reader.readLe32(bits);
            if (!st) return st;
            node->payload = leBitsToFloat(bits);
            return node;
        }

        case WireType::Fixed64: {
            uint64_t bits = 0;
            Status st = reader.readLe64(bits);
            if (!st) return st;
            node->payload = leBitsToDouble(bits);
            return node;
        }

        case WireType::Bytes: {
            uint64_t len = 0;
            Status st = reader.readVarUIntValue(len);
            if (!st) return st;
            if (len > reader.limits().maxStringBytes) {
                return Status::error(ErrorCode::LimitExceeded, "Dynamic Bytes length exceeds limit");
            }
            std::span<const uint8_t> slice;
            st = reader.readSlice(len, slice);
            if (!st) return st;
            st = reader.budget().tryReserve(len, reader.fieldPath());
            if (!st) return st;
            node->payload = std::vector<uint8_t>(slice.begin(), slice.end());
            return node;
        }

        case WireType::Struct: {
            if (reader.depth() + 1 > reader.limits().maxDepth) {
                return Status::error(ErrorCode::DepthLimitExceeded, "Max depth exceeded in DynamicDocument");
            }
            uint64_t byteSize = 0;
            Status st = reader.readVarUIntValue(byteSize);
            if (!st) return st;
            std::span<const uint8_t> slice;
            st = reader.readSlice(byteSize, slice);
            if (!st) return st;

            BinaryReader sub = reader.makeSubReader(slice, reader.depth() + 1);
            uint64_t ver = 0;
            st = sub.readVarUIntValue(ver);
            if (!st) return st;
            uint64_t fieldCount = 0;
            st = sub.readVarUIntValue(fieldCount);
            if (!st) return st;
            if (fieldCount > reader.limits().maxStructFields || fieldCount > sub.remaining() / 3) {
                return Status::error(ErrorCode::InvalidFormat, "Invalid struct field count in DynamicDocument");
            }

            DynamicStructData sd;
            sd.typeId = typeIdHint;
            sd.schemaVersion = static_cast<SchemaVersion>(ver);
            const SchemaTypeEntry* typeSchema = schema.findType(typeIdHint);
            if (typeSchema != nullptr) {
                sd.typeName = typeSchema->typeName;
            }

            uint64_t fieldBytes = 0;
            if (!AllocationBudget::multiplyChecked(fieldCount, sizeof(DynamicField), fieldBytes)) {
                return Status::error(ErrorCode::LimitExceeded, "DynamicStruct field allocation overflow");
            }
            st = sub.budget().tryReserve(fieldBytes, sub.fieldPath());
            if (!st) return st;

            sd.fields.reserve(static_cast<size_t>(fieldCount));
            for (uint64_t i = 0; i < fieldCount; ++i) {
                uint16_t fid = 0;
                uint8_t rawWt = 0;
                st = sub.readLe16(fid);
                if (!st) return st;
                st = sub.readU8(rawWt);
                if (!st) return st;
                if (fid == kInvalidFieldId) {
                    return Status::error(ErrorCode::InvalidFormat, "FieldId 0 is reserved in DynamicStruct");
                }
                if (!isValidWireType(rawWt)) {
                    return Status::error(ErrorCode::InvalidFormat, "Invalid WireType in DynamicStruct");
                }
                const SchemaFieldEntry* fe =
                    typeSchema != nullptr ? typeSchema->findFieldById(fid) : nullptr;
                const TypeId childTypeId = fe != nullptr ? fe->fieldTypeId : kInvalidTypeId;
                const ValueKind childKind = fe != nullptr ? fe->valueKind : ValueKind::Null;
                std::string fieldName = fe != nullptr ? fe->name : ("#" + std::to_string(fid));

                const auto readChild = [&] {
                    return readDynamicNode<kFast>(
                        sub, static_cast<WireType>(rawWt), schema, childTypeId, childKind, factory);
                };
                auto childRes = [&] {
                    if constexpr (kFast) {
                        return readChild();
                    } else {
                        FieldPathScope scope(sub.fieldPath(), fieldName);
                        return readChild();
                    }
                }();
                if (!childRes) return childRes.status();

                sd.fields.push_back(DynamicField{fid, std::move(fieldName), childRes.value()});
            }
            if (sub.remaining() != 0) {
                return Status::error(ErrorCode::InvalidFormat, "Trailing unconsumed bytes in DynamicStruct body");
            }
            st = rejectDuplicateFieldIds(sd.fields);
            if (!st) return st;
            reader.mergeSubBudget(sub);
            node->payload = std::move(sd);
            return node;
        }

        case WireType::Sequence: {
            if (reader.depth() + 1 > reader.limits().maxDepth) {
                return Status::error(ErrorCode::DepthLimitExceeded, "Max depth exceeded in DynamicSequence");
            }
            uint64_t byteSize = 0;
            Status st = reader.readVarUIntValue(byteSize);
            if (!st) return st;
            std::span<const uint8_t> slice;
            st = reader.readSlice(byteSize, slice);
            if (!st) return st;

            BinaryReader sub = reader.makeSubReader(slice, reader.depth() + 1);
            uint64_t count = 0;
            st = sub.readVarUIntValue(count);
            if (!st) return st;
            if (count > reader.limits().maxSequenceElements) {
                return Status::error(ErrorCode::LimitExceeded, "DynamicSequence exceeds maxSequenceElements");
            }
            uint8_t rawElemWt = 0;
            st = sub.readU8(rawElemWt);
            if (!st) return st;
            if (!isValidWireType(rawElemWt)) {
                return Status::error(ErrorCode::InvalidFormat, "Invalid elem WireType in DynamicSequence");
            }
            const WireType elemWt = static_cast<WireType>(rawElemWt);
            if (elemWt != WireType::Null && count > sub.remaining()) {
                return Status::error(ErrorCode::UnexpectedEof, "DynamicSequence count exceeds remaining bytes");
            }

            uint64_t seqReserve = 0;
            if (!AllocationBudget::multiplyChecked(
                    count, sizeof(std::shared_ptr<DynamicNode>), seqReserve)) {
                return Status::error(ErrorCode::LimitExceeded, "DynamicSequence allocation overflow");
            }
            st = sub.budget().tryReserve(seqReserve, sub.fieldPath());
            if (!st) return st;

            DynamicSequenceData seq;
            seq.elemWireType = elemWt;
            seq.elements.reserve(static_cast<size_t>(count));
            for (uint64_t i = 0; i < count; ++i) {
                const auto readElem = [&] {
                    return readDynamicNode<kFast>(sub, elemWt, schema, kInvalidTypeId, ValueKind::Null, factory);
                };
                auto elemRes = [&] {
                    if constexpr (kFast) {
                        return readElem();
                    } else {
                        FieldPathScope scope(sub.fieldPath(), static_cast<size_t>(i));
                        return readElem();
                    }
                }();
                if (!elemRes) return elemRes.status();
                seq.elements.push_back(elemRes.value());
            }
            if (sub.remaining() != 0) {
                return Status::error(ErrorCode::InvalidFormat, "Trailing unconsumed bytes in DynamicSequence body");
            }
            reader.mergeSubBudget(sub);
            node->payload = std::move(seq);
            return node;
        }

        case WireType::BulkPodArray: {
            uint8_t rawKind = 0;
            Status st = reader.readU8(rawKind);
            if (!st) return st;
            if (!isValidBulkPodKind(rawKind)) {
                return Status::error(ErrorCode::InvalidFormat, "Invalid BulkPodKind in DynamicDocument");
            }
            uint64_t count = 0;
            st = reader.readVarUIntValue(count);
            if (!st) return st;
            if (count > reader.limits().maxSequenceElements) {
                return Status::error(ErrorCode::LimitExceeded, "DynamicBulkPod exceeds maxSequenceElements");
            }
            const BulkPodKind kind = static_cast<BulkPodKind>(rawKind);
            uint64_t totalBytes = 0;
            if (!AllocationBudget::multiplyChecked(count, bulkPodElementSize(kind), totalBytes)) {
                return Status::error(ErrorCode::LimitExceeded, "DynamicBulkPod byte overflow");
            }
            std::span<const uint8_t> raw;
            st = reader.readSlice(totalBytes, raw);
            if (!st) return st;
            st = reader.budget().tryReserve(totalBytes, reader.fieldPath());
            if (!st) return st;

            DynamicBulkPodData bp;
            bp.kind = kind;
            bp.count = count;
            bp.rawLittleEndianBytes.assign(raw.begin(), raw.end());
            node->payload = std::move(bp);
            return node;
        }

        case WireType::Map: {
            if (reader.depth() + 1 > reader.limits().maxDepth) {
                return Status::error(ErrorCode::DepthLimitExceeded, "Max depth exceeded in DynamicMap");
            }
            uint64_t byteSize = 0;
            Status st = reader.readVarUIntValue(byteSize);
            if (!st) return st;
            std::span<const uint8_t> slice;
            st = reader.readSlice(byteSize, slice);
            if (!st) return st;

            BinaryReader sub = reader.makeSubReader(slice, reader.depth() + 1);
            uint64_t count = 0;
            st = sub.readVarUIntValue(count);
            if (!st) return st;
            if (count > reader.limits().maxSequenceElements) {
                return Status::error(ErrorCode::LimitExceeded, "DynamicMap exceeds maxSequenceElements");
            }
            uint8_t rawKeyWt = 0, rawValWt = 0;
            st = sub.readU8(rawKeyWt);
            if (!st) return st;
            st = sub.readU8(rawValWt);
            if (!st) return st;
            if (!isValidWireType(rawKeyWt) || !isValidWireType(rawValWt)) {
                return Status::error(ErrorCode::InvalidFormat, "Invalid WireType in DynamicMap");
            }
            if (count > sub.remaining() / 2) {
                return Status::error(ErrorCode::UnexpectedEof, "DynamicMap count exceeds remaining bytes");
            }

            uint64_t mapReserve = 0;
            if (!AllocationBudget::multiplyChecked(count, sizeof(DynamicMapEntry), mapReserve)) {
                return Status::error(ErrorCode::LimitExceeded, "DynamicMap allocation overflow");
            }
            st = sub.budget().tryReserve(mapReserve, sub.fieldPath());
            if (!st) return st;

            DynamicMapData md;
            md.keyWireType = static_cast<WireType>(rawKeyWt);
            md.valWireType = static_cast<WireType>(rawValWt);
            md.entries.reserve(static_cast<size_t>(count));
            for (uint64_t i = 0; i < count; ++i) {
                auto kRes = readDynamicNode<kFast>(sub, md.keyWireType, schema, kInvalidTypeId, ValueKind::Null, factory);
                if (!kRes) return kRes.status();
                auto vRes = readDynamicNode<kFast>(sub, md.valWireType, schema, kInvalidTypeId, ValueKind::Null, factory);
                if (!vRes) return vRes.status();
                md.entries.push_back(DynamicMapEntry{kRes.value(), vRes.value()});
            }
            if (sub.remaining() != 0) {
                return Status::error(ErrorCode::InvalidFormat, "Trailing unconsumed bytes in DynamicMap body");
            }
            reader.mergeSubBudget(sub);
            node->payload = std::move(md);
            return node;
        }

        case WireType::Optional: {
            if (reader.depth() + 1 > reader.limits().maxDepth) {
                return Status::error(ErrorCode::DepthLimitExceeded, "Max depth exceeded in DynamicOptional");
            }
            uint8_t hasVal = 0;
            Status st = reader.readU8(hasVal);
            if (!st) return st;
            if (hasVal > 1) {
                return Status::error(ErrorCode::InvalidFormat, "Invalid Optional byte in DynamicDocument");
            }
            DynamicOptionalData od;
            od.hasValue = (hasVal == 1);
            if (od.hasValue) {
                uint8_t rawInner = 0;
                st = reader.readU8(rawInner);
                if (!st) return st;
                if (!isValidWireType(rawInner)) {
                    return Status::error(ErrorCode::InvalidFormat, "Invalid inner WireType in DynamicOptional");
                }
                od.innerWireType = static_cast<WireType>(rawInner);
                BinaryReader::DepthScope depthScope(reader);
                auto innerRes = readDynamicNode<kFast>(
                    reader, od.innerWireType, schema, kInvalidTypeId, ValueKind::Null, factory);
                if (!innerRes) return innerRes.status();
                od.value = innerRes.value();
            }
            node->payload = std::move(od);
            return node;
        }

        case WireType::Variant: {
            if (reader.depth() + 1 > reader.limits().maxDepth) {
                return Status::error(ErrorCode::DepthLimitExceeded, "Max depth exceeded in DynamicVariant");
            }
            uint64_t byteSize = 0;
            Status st = reader.readVarUIntValue(byteSize);
            if (!st) return st;
            std::span<const uint8_t> slice;
            st = reader.readSlice(byteSize, slice);
            if (!st) return st;

            BinaryReader sub = reader.makeSubReader(slice, reader.depth() + 1);
            DynamicVariantData vd;
            st = sub.readLe64(vd.concreteTypeId);
            if (!st) return st;
            if (vd.concreteTypeId != kInvalidTypeId) {
                uint8_t rawInner = 0;
                st = sub.readU8(rawInner);
                if (!st) return st;
                if (!isValidWireType(rawInner)) {
                    return Status::error(ErrorCode::InvalidFormat, "Invalid inner WireType in DynamicVariant");
                }
                vd.innerWireType = static_cast<WireType>(rawInner);
                if (const SchemaTypeEntry* te = schema.findType(vd.concreteTypeId)) {
                    vd.concreteTypeName = te->typeName;
                }
                auto innerRes = readDynamicNode<kFast>(
                    sub, vd.innerWireType, schema, vd.concreteTypeId, ValueKind::Null, factory);
                if (!innerRes) return innerRes.status();
                vd.value = innerRes.value();
            }
            if (sub.remaining() != 0) {
                return Status::error(ErrorCode::InvalidFormat, "Trailing unconsumed bytes in DynamicVariant body");
            }
            reader.mergeSubBudget(sub);
            node->payload = std::move(vd);
            return node;
        }
    }
    return Status::error(ErrorCode::InvalidFormat, "Unsupported WireType in DynamicDocument");
}

Status writeDynamicNode(BinaryWriter& writer, const DynamicNode& node) {
    Status shapeSt = validateDynamicNodeShape(node);
    if (!shapeSt) return shapeSt;
    switch (node.wireType) {
        case WireType::Null:
            return Status::ok();
        case WireType::VarIntUnsigned:
            writer.writeVarUIntValue(std::get<uint64_t>(node.payload));
            return Status::ok();
        case WireType::VarIntSigned:
            writer.writeVarSIntValue(std::get<int64_t>(node.payload));
            return Status::ok();
        case WireType::Fixed32:
            writer.writeLe32(floatToLeBits(std::get<float>(node.payload), writer.options().deterministic));
            return Status::ok();
        case WireType::Fixed64:
            writer.writeLe64(doubleToLeBits(std::get<double>(node.payload), writer.options().deterministic));
            return Status::ok();
        case WireType::Bytes: {
            const auto& bytes = std::get<std::vector<uint8_t>>(node.payload);
            writer.writeVarUIntValue(static_cast<uint64_t>(bytes.size()));
            writer.writeRawBytes(bytes.data(), bytes.size());
            return Status::ok();
        }
        case WireType::Struct: {
            const auto& sd = std::get<DynamicStructData>(node.payload);
            std::vector<const DynamicField*> ordered;
            ordered.reserve(sd.fields.size());
            for (const auto& f : sd.fields) {
                ordered.push_back(&f);
            }
            if (writer.options().deterministic) {
                // Ids are unique (validated above); stable_sort keeps the result independent of the
                // std::sort implementation anyway.
                std::stable_sort(ordered.begin(), ordered.end(), [](const DynamicField* a, const DynamicField* b) {
                    return a->id < b->id;
                });
            }
            BinaryWriter sub(writer.options());
            sub.writeVarUIntValue(static_cast<uint64_t>(sd.schemaVersion));
            sub.writeVarUIntValue(static_cast<uint64_t>(ordered.size()));
            for (const DynamicField* f : ordered) {
                sub.writeLe16(f->id);
                sub.writeU8(static_cast<uint8_t>(f->value->wireType));
                Status st = writeDynamicNode(sub, *f->value);
                if (!st) return st;
            }
            const auto& body = sub.buffer();
            writer.writeVarUIntValue(static_cast<uint64_t>(body.size()));
            writer.writeRawBytes(body.data(), body.size());
            return Status::ok();
        }
        case WireType::Sequence: {
            const auto& seq = std::get<DynamicSequenceData>(node.payload);
            BinaryWriter sub(writer.options());
            sub.writeVarUIntValue(static_cast<uint64_t>(seq.elements.size()));
            sub.writeU8(static_cast<uint8_t>(seq.elemWireType));
            for (const auto& elem : seq.elements) {
                Status st = writeDynamicNode(sub, *elem);
                if (!st) return st;
            }
            const auto& body = sub.buffer();
            writer.writeVarUIntValue(static_cast<uint64_t>(body.size()));
            writer.writeRawBytes(body.data(), body.size());
            return Status::ok();
        }
        case WireType::BulkPodArray: {
            const auto& bp = std::get<DynamicBulkPodData>(node.payload);
            writer.writeU8(static_cast<uint8_t>(bp.kind));
            writer.writeVarUIntValue(bp.count);
            writer.writeRawBytes(bp.rawLittleEndianBytes.data(), bp.rawLittleEndianBytes.size());
            return Status::ok();
        }
        case WireType::Map: {
            const auto& md = std::get<DynamicMapData>(node.payload);
            BinaryWriter sub(writer.options());
            sub.writeVarUIntValue(static_cast<uint64_t>(md.entries.size()));
            sub.writeU8(static_cast<uint8_t>(md.keyWireType));
            sub.writeU8(static_cast<uint8_t>(md.valWireType));
            for (const auto& kv : md.entries) {
                Status st = writeDynamicNode(sub, *kv.key);
                if (!st) return st;
                st = writeDynamicNode(sub, *kv.value);
                if (!st) return st;
            }
            const auto& body = sub.buffer();
            writer.writeVarUIntValue(static_cast<uint64_t>(body.size()));
            writer.writeRawBytes(body.data(), body.size());
            return Status::ok();
        }
        case WireType::Optional: {
            const auto& od = std::get<DynamicOptionalData>(node.payload);
            if (!od.hasValue || !od.value) {
                writer.writeU8(0);
                return Status::ok();
            }
            writer.writeU8(1);
            writer.writeU8(static_cast<uint8_t>(od.innerWireType));
            return writeDynamicNode(writer, *od.value);
        }
        case WireType::Variant: {
            const auto& vd = std::get<DynamicVariantData>(node.payload);
            BinaryWriter sub(writer.options());
            sub.writeLe64(vd.concreteTypeId);
            if (vd.concreteTypeId != kInvalidTypeId && vd.value) {
                sub.writeU8(static_cast<uint8_t>(vd.innerWireType));
                Status st = writeDynamicNode(sub, *vd.value);
                if (!st) return st;
            }
            const auto& body = sub.buffer();
            writer.writeVarUIntValue(static_cast<uint64_t>(body.size()));
            writer.writeRawBytes(body.data(), body.size());
            return Status::ok();
        }
    }
    return Status::error(ErrorCode::InvalidFormat, "Unsupported WireType in DynamicDocument write");
}

void diffNodes(
    const std::string& path,
    const DynamicNode& a,
    const DynamicNode& b,
    std::vector<DiffEntry>& out) {
    if (a.wireType != b.wireType) {
        out.push_back(DiffEntry{DiffEntry::Kind::Modified, path, a.formatShort(), b.formatShort()});
        return;
    }

    switch (a.wireType) {
        case WireType::Null:
            return;
        case WireType::VarIntUnsigned:
            if (std::get<uint64_t>(a.payload) != std::get<uint64_t>(b.payload)) {
                out.push_back(DiffEntry{DiffEntry::Kind::Modified, path, a.formatShort(), b.formatShort()});
            }
            return;
        case WireType::VarIntSigned:
            if (std::get<int64_t>(a.payload) != std::get<int64_t>(b.payload)) {
                out.push_back(DiffEntry{DiffEntry::Kind::Modified, path, a.formatShort(), b.formatShort()});
            }
            return;
        case WireType::Fixed32:
            if (floatToLeBits(std::get<float>(a.payload), true) !=
                floatToLeBits(std::get<float>(b.payload), true)) {
                out.push_back(DiffEntry{DiffEntry::Kind::Modified, path, a.formatShort(), b.formatShort()});
            }
            return;
        case WireType::Fixed64:
            if (doubleToLeBits(std::get<double>(a.payload), true) !=
                doubleToLeBits(std::get<double>(b.payload), true)) {
                out.push_back(DiffEntry{DiffEntry::Kind::Modified, path, a.formatShort(), b.formatShort()});
            }
            return;
        case WireType::Bytes:
            if (std::get<std::vector<uint8_t>>(a.payload) != std::get<std::vector<uint8_t>>(b.payload)) {
                out.push_back(DiffEntry{DiffEntry::Kind::Modified, path, a.formatShort(), b.formatShort()});
            }
            return;
        case WireType::BulkPodArray: {
            const auto& ba = std::get<DynamicBulkPodData>(a.payload);
            const auto& bb = std::get<DynamicBulkPodData>(b.payload);
            if (ba.kind != bb.kind || ba.count != bb.count ||
                ba.rawLittleEndianBytes != bb.rawLittleEndianBytes) {
                out.push_back(DiffEntry{DiffEntry::Kind::Modified, path, a.formatShort(), b.formatShort()});
            }
            return;
        }
        case WireType::Struct: {
            const auto& sa = std::get<DynamicStructData>(a.payload);
            const auto& sb = std::get<DynamicStructData>(b.payload);
            for (const auto& fa : sa.fields) {
                const std::string childPath = path.empty() ? fa.name : (path + "." + fa.name);
                const DynamicField* fb = sb.findFieldById(fa.id);
                if (fb == nullptr) {
                    out.push_back(DiffEntry{DiffEntry::Kind::Removed, childPath, fa.value->formatShort(), ""});
                } else {
                    diffNodes(childPath, *fa.value, *fb->value, out);
                }
            }
            for (const auto& fb : sb.fields) {
                if (sa.findFieldById(fb.id) == nullptr) {
                    const std::string childPath = path.empty() ? fb.name : (path + "." + fb.name);
                    out.push_back(DiffEntry{DiffEntry::Kind::Added, childPath, "", fb.value->formatShort()});
                }
            }
            return;
        }
        case WireType::Sequence: {
            const auto& qa = std::get<DynamicSequenceData>(a.payload);
            const auto& qb = std::get<DynamicSequenceData>(b.payload);
            const size_t maxN = (qa.elements.size() > qb.elements.size()) ? qa.elements.size() : qb.elements.size();
            for (size_t i = 0; i < maxN; ++i) {
                const std::string childPath = path + "[" + std::to_string(i) + "]";
                if (i >= qa.elements.size()) {
                    out.push_back(DiffEntry{DiffEntry::Kind::Added, childPath, "", qb.elements[i]->formatShort()});
                } else if (i >= qb.elements.size()) {
                    out.push_back(DiffEntry{DiffEntry::Kind::Removed, childPath, qa.elements[i]->formatShort(), ""});
                } else {
                    diffNodes(childPath, *qa.elements[i], *qb.elements[i], out);
                }
            }
            return;
        }
        case WireType::Map: {
            const auto& ma = std::get<DynamicMapData>(a.payload);
            const auto& mb = std::get<DynamicMapData>(b.payload);

            auto encodeCanonicalKey = [](const DynamicNode& keyNode) -> std::string {
                BinaryWriter bw;
                bw.writeU8(static_cast<uint8_t>(keyNode.wireType));
                (void)writeDynamicNode(bw, keyNode);
                const auto& buf = bw.buffer();
                return std::string(reinterpret_cast<const char*>(buf.data()), buf.size());
            };

            struct MapRef {
                const DynamicNode* key = nullptr;
                const DynamicNode* value = nullptr;
            };
            std::map<std::string, MapRef> mapA;
            std::map<std::string, MapRef> mapB;
            for (const auto& entry : ma.entries) {
                mapA[encodeCanonicalKey(*entry.key)] = MapRef{entry.key.get(), entry.value.get()};
            }
            for (const auto& entry : mb.entries) {
                mapB[encodeCanonicalKey(*entry.key)] = MapRef{entry.key.get(), entry.value.get()};
            }

            for (const auto& [canonKey, refA] : mapA) {
                const std::string kPath = path + "[" + refA.key->formatShort() + "]";
                auto itB = mapB.find(canonKey);
                if (itB == mapB.end()) {
                    out.push_back(DiffEntry{DiffEntry::Kind::Removed, kPath, refA.value->formatShort(), ""});
                } else {
                    diffNodes(kPath, *refA.value, *itB->second.value, out);
                }
            }
            for (const auto& [canonKey, refB] : mapB) {
                if (mapA.find(canonKey) == mapA.end()) {
                    const std::string kPath = path + "[" + refB.key->formatShort() + "]";
                    out.push_back(DiffEntry{DiffEntry::Kind::Added, kPath, "", refB.value->formatShort()});
                }
            }
            return;
        }
        case WireType::Optional: {
            const auto& oa = std::get<DynamicOptionalData>(a.payload);
            const auto& ob = std::get<DynamicOptionalData>(b.payload);
            if (!oa.hasValue && !ob.hasValue) return;
            if (!oa.hasValue && ob.hasValue) {
                out.push_back(DiffEntry{DiffEntry::Kind::Added, path, "null", ob.value->formatShort()});
                return;
            }
            if (oa.hasValue && !ob.hasValue) {
                out.push_back(DiffEntry{DiffEntry::Kind::Removed, path, oa.value->formatShort(), "null"});
                return;
            }
            diffNodes(path, *oa.value, *ob.value, out);
            return;
        }
        case WireType::Variant: {
            const auto& va = std::get<DynamicVariantData>(a.payload);
            const auto& vb = std::get<DynamicVariantData>(b.payload);
            if (va.concreteTypeId != vb.concreteTypeId) {
                out.push_back(DiffEntry{DiffEntry::Kind::Modified, path, a.formatShort(), b.formatShort()});
                return;
            }
            if (va.value && vb.value) {
                diffNodes(path, *va.value, *vb.value, out);
            }
            return;
        }
    }
}

void dumpNodeTree(const DynamicNode& node, int indent, std::ostringstream& oss) {
    const std::string pad(static_cast<size_t>(indent) * 2, ' ');
    if (node.wireType == WireType::Struct) {
        const auto& sd = std::get<DynamicStructData>(node.payload);
        oss << pad << (sd.typeName.empty() ? ("Type#" + std::to_string(sd.typeId)) : sd.typeName)
            << " (v" << sd.schemaVersion << ") {\n";
        for (const auto& f : sd.fields) {
            if (f.value->wireType == WireType::Struct) {
                oss << pad << "  " << f.name << " [#" << f.id << "]:\n";
                dumpNodeTree(*f.value, indent + 2, oss);
            } else {
                oss << pad << "  " << f.name << " [#" << f.id << "] = " << f.value->formatShort() << "\n";
            }
        }
        oss << pad << "}\n";
    } else {
        oss << pad << node.formatShort() << "\n";
    }
}

} // namespace

Result<DynamicDocument> DynamicDocument::readFromBytes(
    std::span<const uint8_t> fileBytes,
    const ReadOptions& opts) {
    CYKIVE_TRACE_SCOPE("CyKive.Dynamic.Read");
    DynamicDocument doc;
    Status st = decodeFileHeader(fileBytes, doc.header);
    if (!st) return st;

    if (doc.header.payloadSize != fileBytes.size() - kFileHeaderSize) {
        return Status::error(ErrorCode::UnexpectedEof, "Header payloadSize does not match buffer size");
    }

    const std::span<const uint8_t> rawPayload(
        fileBytes.data() + kFileHeaderSize,
        static_cast<size_t>(doc.header.payloadSize));

    Status checksumSt = BinaryReader::verifyPayloadChecksum(doc.header, rawPayload, opts.limits);
    if (!checksumSt) {
        return checksumSt;
    }

    std::vector<uint8_t> decompressedStorage;
    std::span<const uint8_t> bodySpan = rawPayload;
    if (hasFlag(doc.header.flags, HeaderFlags::CompressedBlocks)) {
        if (opts.compression == nullptr) {
            return Status::error(ErrorCode::CompressionError, "Compressed document requires ICompressionCodec");
        }
        if (rawPayload.size() < 4) {
            return Status::error(ErrorCode::UnexpectedEof, "Truncated compressed header");
        }
        const uint32_t cid = loadLe32(rawPayload.data());
        if (cid != opts.compression->codecId()) {
            return Status::error(ErrorCode::CompressionError, "Compression codec ID mismatch");
        }
        size_t pos = 4;
        uint64_t uncompSize = 0;
        st = readVarUInt(rawPayload.data(), rawPayload.size(), pos, uncompSize);
        if (!st) return st;
        st = opts.compression->decompress(
            rawPayload.subspan(pos), uncompSize, decompressedStorage, opts.limits);
        if (!st) return st;
        bodySpan = decompressedStorage;
    }

    BinaryReader reader(bodySpan, opts);
    size_t rootOffset = 0;
    if (hasFlag(doc.header.flags, HeaderFlags::EmbeddedSchema)) {
        uint64_t schemaSize = 0;
        st = reader.readVarUIntValue(schemaSize);
        if (!st) return st;
        std::span<const uint8_t> schemaSlice;
        st = reader.readSlice(schemaSize, schemaSlice);
        if (!st) return st;
        auto schemaRes = SchemaTable::decode(schemaSlice, opts.limits);
        if (!schemaRes) return schemaRes.status();
        doc.schema = std::move(schemaRes.value());
        rootOffset = reader.position();
    }

    {
        DynamicPoolRef pool;
        const DynamicNodeFactory<true> fast{pool.get()};
        auto rootRes = readDynamicNode<true>(
            reader, WireType::Struct, doc.schema, doc.header.rootTypeId, ValueKind::Struct, fast);
        if (rootRes && reader.remaining() == 0) {
            doc.root = std::move(rootRes.value());
            return doc;
        }
    }

    // Rejected document: the reference decoder reports the exact Status (with its field path).
    BinaryReader reference(bodySpan, opts);
    std::span<const uint8_t> skipped;
    st = reference.readSlice(rootOffset, skipped);
    if (!st) return st;
    const DynamicNodeFactory<false> plain{};
    auto rootRes = readDynamicNode<false>(
        reference, WireType::Struct, doc.schema, doc.header.rootTypeId, ValueKind::Struct, plain);
    if (!rootRes) return rootRes.status();
    if (reference.remaining() != 0) {
        return Status::error(ErrorCode::InvalidFormat, "Trailing unconsumed bytes after root Struct");
    }
    doc.root = rootRes.value();
    return doc;
}

Result<std::vector<uint8_t>> DynamicDocument::writeToBytes(const WriteOptions& opts) const {
    CYKIVE_TRACE_SCOPE("CyKive.Dynamic.Write");
    if (!root || root->wireType != WireType::Struct) {
        return Status::error(ErrorCode::InvalidArgument, "DynamicDocument root must be a Struct");
    }

    BinaryWriter bodyWriter(opts);
    const bool embed = opts.embedSchema || !schema.empty();
    if (embed) {
        const std::vector<uint8_t> schemaBytes = schema.encode();
        bodyWriter.writeVarUIntValue(static_cast<uint64_t>(schemaBytes.size()));
        bodyWriter.writeRawBytes(schemaBytes.data(), schemaBytes.size());
    }
    Status st = writeDynamicNode(bodyWriter, *root);
    if (!st) return st;

    std::vector<uint8_t> rawBody = bodyWriter.takeBuffer();
    std::vector<uint8_t> payload;
    HeaderFlags flags = HeaderFlags::None;
    if (opts.deterministic) flags |= HeaderFlags::Deterministic;
    if (embed) flags |= HeaderFlags::EmbeddedSchema;
    if (opts.computeChecksum) flags |= HeaderFlags::HasChecksum;

    if (opts.compression != nullptr) {
        std::vector<uint8_t> compressed;
        st = opts.compression->compress(rawBody, compressed);
        if (!st) return st;
        flags |= HeaderFlags::CompressedBlocks;
        uint8_t cidBuf[4];
        storeLe32(cidBuf, opts.compression->codecId());
        payload.insert(payload.end(), cidBuf, cidBuf + 4);
        writeVarUInt(payload, static_cast<uint64_t>(rawBody.size()));
        payload.insert(payload.end(), compressed.begin(), compressed.end());
    } else {
        payload = std::move(rawBody);
    }

    FileHeader outHeader = header;
    outHeader.magic = kFileMagic;
    outHeader.flags = flags;
    const auto& rootStruct = std::get<DynamicStructData>(root->payload);
    if (outHeader.rootTypeId == kInvalidTypeId) {
        outHeader.rootTypeId = rootStruct.typeId;
    }
    outHeader.rootSchemaVersion = rootStruct.schemaVersion;
    outHeader.payloadSize = static_cast<uint64_t>(payload.size());
    outHeader.checksumXxh64 = opts.computeChecksum ? xxh64(payload.data(), payload.size(), 0ULL) : 0ULL;

    std::vector<uint8_t> file(kFileHeaderSize + payload.size());
    encodeFileHeader(outHeader, file.data());
    if (!payload.empty()) {
        bulkCopyBytes(file.data() + kFileHeaderSize, payload.data(), payload.size());
    }
    return file;
}

std::vector<DiffEntry> DynamicDocument::diff(const DynamicDocument& a, const DynamicDocument& b) {
    CYKIVE_TRACE_SCOPE("CyKive.Dynamic.Diff");
    std::vector<DiffEntry> entries;
    if (!a.root && !b.root) {
        return entries;
    }
    if (!a.root || !b.root) {
        entries.push_back(DiffEntry{
            DiffEntry::Kind::Modified,
            "<root>",
            a.root ? a.root->formatShort() : "null",
            b.root ? b.root->formatShort() : "null"});
        return entries;
    }
    diffNodes("", *a.root, *b.root, entries);
    return entries;
}

std::string DynamicDocument::dumpSummary() const {
    std::ostringstream oss;
    oss << "CyKive Document: rootTypeId=0x" << std::hex << header.rootTypeId << std::dec
        << " version=" << header.rootSchemaVersion
        << " payloadBytes=" << header.payloadSize
        << " embeddedSchema=" << (hasFlag(header.flags, HeaderFlags::EmbeddedSchema) ? "yes" : "no")
        << " compressed=" << (hasFlag(header.flags, HeaderFlags::CompressedBlocks) ? "yes" : "no")
        << " checksum=0x" << std::hex << header.checksumXxh64 << std::dec << "\n";
    if (root) {
        dumpNodeTree(*root, 0, oss);
    }
    return oss.str();
}

} // namespace cykive
