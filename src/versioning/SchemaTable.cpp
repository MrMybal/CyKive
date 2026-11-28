#include "cykive/versioning/SchemaTable.h"

#include "cykive/binary/WireFormat.h"
#include "cykive/core/Endian.h"

namespace cykive {

void SchemaTable::addOrReplaceType(SchemaTypeEntry entry) {
    for (auto& existing : types) {
        if (existing.typeId == entry.typeId) {
            existing = std::move(entry);
            return;
        }
    }
    types.push_back(std::move(entry));
}

void SchemaTable::sortDeterministic() {
    std::sort(types.begin(), types.end(), [](const SchemaTypeEntry& a, const SchemaTypeEntry& b) {
        return a.typeId < b.typeId;
    });
    for (auto& t : types) {
        std::sort(
            t.fields.begin(),
            t.fields.end(),
            [](const SchemaFieldEntry& a, const SchemaFieldEntry& b) { return a.id < b.id; });
    }
}

std::vector<uint8_t> SchemaTable::encode() const {
    SchemaTable copy = *this;
    copy.sortDeterministic();

    std::vector<uint8_t> out;
    writeVarUInt(out, static_cast<uint64_t>(copy.types.size()));

    for (const auto& t : copy.types) {
        uint8_t u64Buf[8];
        storeLe64(u64Buf, t.typeId);
        out.insert(out.end(), u64Buf, u64Buf + 8);
        writeVarUInt(out, static_cast<uint64_t>(t.version));
        writeVarUInt(out, static_cast<uint64_t>(t.typeName.size()));
        out.insert(out.end(), t.typeName.begin(), t.typeName.end());

        writeVarUInt(out, static_cast<uint64_t>(t.fields.size()));
        for (const auto& f : t.fields) {
            uint8_t u16Buf[2];
            storeLe16(u16Buf, f.id);
            out.insert(out.end(), u16Buf, u16Buf + 2);
            out.push_back(static_cast<uint8_t>(f.wireType));
            out.push_back(static_cast<uint8_t>(f.valueKind));
            storeLe64(u64Buf, f.fieldTypeId);
            out.insert(out.end(), u64Buf, u64Buf + 8);
            writeVarUInt(out, static_cast<uint64_t>(f.flags));

            writeVarUInt(out, static_cast<uint64_t>(f.name.size()));
            out.insert(out.end(), f.name.begin(), f.name.end());

            writeVarUInt(out, static_cast<uint64_t>(f.aliases.size()));
            for (const auto& alias : f.aliases) {
                writeVarUInt(out, static_cast<uint64_t>(alias.size()));
                out.insert(out.end(), alias.begin(), alias.end());
            }
        }
    }
    return out;
}

Result<SchemaTable> SchemaTable::decode(std::span<const uint8_t> bytes, const ReadLimits& limits) {
    SchemaTable table;
    if (bytes.empty()) {
        return table;
    }

    AllocationBudget budget(limits.maxTotalAllocationBytes);
    const uint8_t* data = bytes.data();
    const size_t size = bytes.size();
    size_t pos = 0;

    auto readStr = [&](std::string& dst) -> Status {
        uint64_t len = 0;
        Status st = readVarUInt(data, size, pos, len);
        if (!st) return st;
        if (len > limits.maxStringBytes || len > size - pos) {
            return Status::error(ErrorCode::UnexpectedEof, "Invalid string length in SchemaTable");
        }
        st = budget.tryReserve(len);
        if (!st) return st;
        dst.assign(reinterpret_cast<const char*>(data + pos), static_cast<size_t>(len));
        pos += static_cast<size_t>(len);
        return Status::ok();
    };

    uint64_t typeCount = 0;
    Status st = readVarUInt(data, size, pos, typeCount);
    if (!st) return st;
    if (typeCount > limits.maxSchemaTypes) {
        return Status::error(ErrorCode::LimitExceeded, "SchemaTable type count exceeds maxSchemaTypes");
    }
    if (typeCount > (size - pos) / 10) {
        return Status::error(ErrorCode::UnexpectedEof, "SchemaTable type count exceeds buffer size");
    }

    uint64_t typeReserve = 0;
    if (!AllocationBudget::multiplyChecked(typeCount, sizeof(SchemaTypeEntry), typeReserve)) {
        return Status::error(ErrorCode::LimitExceeded, "SchemaTable type allocation overflow");
    }
    st = budget.tryReserve(typeReserve);
    if (!st) return st;

    table.types.reserve(static_cast<size_t>(typeCount));
    for (uint64_t ti = 0; ti < typeCount; ++ti) {
        if (size - pos < 8) {
            return Status::error(ErrorCode::UnexpectedEof, "Truncated TypeId in SchemaTable");
        }
        SchemaTypeEntry entry;
        entry.typeId = loadLe64(data + pos);
        pos += 8;

        uint64_t ver = 0;
        st = readVarUInt(data, size, pos, ver);
        if (!st) return st;
        entry.version = static_cast<SchemaVersion>(ver);

        st = readStr(entry.typeName);
        if (!st) return st;

        uint64_t fieldCount = 0;
        st = readVarUInt(data, size, pos, fieldCount);
        if (!st) return st;
        if (fieldCount > limits.maxStructFields) {
            return Status::error(ErrorCode::LimitExceeded, "SchemaTable field count exceeds maxStructFields");
        }
        if (fieldCount > (size - pos) / 12) {
            return Status::error(ErrorCode::UnexpectedEof, "SchemaTable field count exceeds buffer size");
        }

        uint64_t fieldReserve = 0;
        if (!AllocationBudget::multiplyChecked(fieldCount, sizeof(SchemaFieldEntry), fieldReserve)) {
            return Status::error(ErrorCode::LimitExceeded, "SchemaTable field allocation overflow");
        }
        st = budget.tryReserve(fieldReserve);
        if (!st) return st;

        entry.fields.reserve(static_cast<size_t>(fieldCount));
        for (uint64_t fi = 0; fi < fieldCount; ++fi) {
            if (size - pos < 12) {
                return Status::error(ErrorCode::UnexpectedEof, "Truncated field header in SchemaTable");
            }
            SchemaFieldEntry fe;
            fe.id = loadLe16(data + pos);
            pos += 2;
            const uint8_t rawWt = data[pos++];
            const uint8_t rawVk = data[pos++];
            if (!isValidWireType(rawWt)) {
                return Status::error(ErrorCode::InvalidFormat, "Invalid WireType in SchemaTable");
            }
            if (rawVk > static_cast<uint8_t>(ValueKind::PolymorphicPtr)) {
                return Status::error(ErrorCode::InvalidFormat, "Invalid ValueKind in SchemaTable");
            }
            fe.wireType = static_cast<WireType>(rawWt);
            fe.valueKind = static_cast<ValueKind>(rawVk);
            fe.fieldTypeId = loadLe64(data + pos);
            pos += 8;

            uint64_t rawFlags = 0;
            st = readVarUInt(data, size, pos, rawFlags);
            if (!st) return st;
            fe.flags = static_cast<FieldFlags>(rawFlags);

            st = readStr(fe.name);
            if (!st) return st;

            uint64_t aliasCount = 0;
            st = readVarUInt(data, size, pos, aliasCount);
            if (!st) return st;
            if (aliasCount > 256 || aliasCount > size - pos) {
                return Status::error(ErrorCode::LimitExceeded, "Invalid alias count in SchemaTable");
            }
            fe.aliases.reserve(static_cast<size_t>(aliasCount));
            for (uint64_t ai = 0; ai < aliasCount; ++ai) {
                std::string alias;
                st = readStr(alias);
                if (!st) return st;
                fe.aliases.push_back(std::move(alias));
            }
            entry.fields.push_back(std::move(fe));
        }
        table.types.push_back(std::move(entry));
    }
    if (pos != size) {
        return Status::error(ErrorCode::InvalidFormat, "Trailing unconsumed bytes in SchemaTable");
    }

    return table;
}

} // namespace cykive
