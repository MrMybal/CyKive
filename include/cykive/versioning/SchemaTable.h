#pragma once

#include <algorithm>
#include <cstdint>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "cykive/core/Limits.h"
#include "cykive/core/Status.h"
#include "cykive/core/Types.h"
#include "cykive/reflect/FieldMeta.h"
#include "cykive/reflect/Schema.h"
#include "cykive/reflect/StlAdapters.h"
#include "cykive/reflect/TypeRegistry.h"

namespace cykive {

struct SchemaFieldEntry {
    FieldId id = kInvalidFieldId;
    std::string name;
    std::vector<std::string> aliases;
    WireType wireType = WireType::Null;
    ValueKind valueKind = ValueKind::Null;
    TypeId fieldTypeId = kInvalidTypeId;
    FieldFlags flags = FieldFlags::None;

    [[nodiscard]] bool operator==(const SchemaFieldEntry&) const = default;
};

struct SchemaTypeEntry {
    TypeId typeId = kInvalidTypeId;
    std::string typeName;
    SchemaVersion version = 1;
    std::vector<SchemaFieldEntry> fields;

    [[nodiscard]] const SchemaFieldEntry* findFieldById(FieldId id) const noexcept {
        for (const auto& f : fields) {
            if (f.id == id) {
                return &f;
            }
        }
        return nullptr;
    }

    [[nodiscard]] const SchemaFieldEntry* findFieldByName(std::string_view name) const noexcept {
        for (const auto& f : fields) {
            if (f.name == name) {
                return &f;
            }
            for (const auto& a : f.aliases) {
                if (a == name) {
                    return &f;
                }
            }
        }
        return nullptr;
    }

    [[nodiscard]] bool operator==(const SchemaTypeEntry&) const = default;
};

class SchemaTable {
public:
    std::vector<SchemaTypeEntry> types;

    [[nodiscard]] bool empty() const noexcept { return types.empty(); }

    [[nodiscard]] const SchemaTypeEntry* findType(TypeId id) const noexcept {
        for (const auto& t : types) {
            if (t.typeId == id) {
                return &t;
            }
        }
        return nullptr;
    }

    [[nodiscard]] const SchemaTypeEntry* findTypeByName(std::string_view name) const noexcept {
        for (const auto& t : types) {
            if (t.typeName == name) {
                return &t;
            }
        }
        return nullptr;
    }

    void addOrReplaceType(SchemaTypeEntry entry);
    void sortDeterministic();

    [[nodiscard]] std::vector<uint8_t> encode() const;
    [[nodiscard]] static Result<SchemaTable> decode(
        std::span<const uint8_t> bytes,
        const ReadLimits& limits = {});

    template <HasTypeSchema T>
    [[nodiscard]] static SchemaTable buildFromType(const TypeRegistry* registry = nullptr) {
        SchemaTable table;
        std::set<TypeId> visited;
        collectTypeRecursive<T>(table, visited);

        // Also include any registered derived types from TypeRegistry if provided.
        if (registry != nullptr) {
            for (const TypeInfo* info : registry->allTypes()) {
                if (info == nullptr || visited.count(info->typeId) != 0) {
                    continue;
                }
                SchemaTypeEntry entry;
                entry.typeId = info->typeId;
                entry.typeName = info->typeName;
                entry.version = info->version;
                for (const auto& rf : info->fields) {
                    SchemaFieldEntry fe;
                    fe.id = rf.meta.id;
                    fe.name = rf.meta.name;
                    fe.aliases = rf.meta.aliases;
                    fe.wireType = rf.meta.wireType;
                    fe.valueKind = rf.meta.valueKind;
                    fe.fieldTypeId = rf.meta.fieldTypeId;
                    fe.flags = rf.meta.flags;
                    entry.fields.push_back(std::move(fe));
                }
                table.addOrReplaceType(std::move(entry));
                visited.insert(info->typeId);
            }
        }
        table.sortDeterministic();
        return table;
    }

    [[nodiscard]] bool operator==(const SchemaTable&) const = default;

private:
    template <typename T>
    static void collectFieldMemberType(SchemaTable& table, std::set<TypeId>& visited) {
        using U = std::remove_cvref_t<T>;
        if constexpr (HasTypeSchema<U>) {
            collectTypeRecursive<U>(table, visited);
        } else if constexpr (kIsStdVector<U> || kIsStdArray<U> || kIsStdSpan<U>) {
            collectFieldMemberType<typename U::value_type>(table, visited);
        } else if constexpr (kIsStdOptional<U>) {
            collectFieldMemberType<typename U::value_type>(table, visited);
        } else if constexpr (kIsMapLike<U>) {
            collectFieldMemberType<typename U::key_type>(table, visited);
            collectFieldMemberType<typename U::mapped_type>(table, visited);
        } else if constexpr (kIsSmartPtr<U>) {
            collectFieldMemberType<typename U::element_type>(table, visited);
        } else if constexpr (kIsStdVariant<U>) {
            collectVariantTypes<U>(table, visited, std::make_index_sequence<std::variant_size_v<U>>{});
        }
    }

    template <typename VariantT, size_t... Is>
    static void collectVariantTypes(
        SchemaTable& table,
        std::set<TypeId>& visited,
        std::index_sequence<Is...>) {
        (collectFieldMemberType<std::variant_alternative_t<Is, VariantT>>(table, visited), ...);
    }

    template <typename T>
    struct SchemaCollectVisitor : SchemaVisitorBase<SchemaCollectVisitor<T>> {
        SchemaTable& table;
        std::set<TypeId>& visited;
        SchemaTypeEntry& entry;

        SchemaCollectVisitor(SchemaTable& tbl, std::set<TypeId>& vis, SchemaTypeEntry& e)
            : table(tbl), visited(vis), entry(e) {}

        template <typename Owner, typename MemberT>
        void onField(FieldMeta& meta, MemberT Owner::* /*ptr*/, const MemberT* /*defaultVal*/) {
            if (hasFlag(meta.flags, FieldFlags::Transient)) {
                return;
            }
            SchemaFieldEntry fe;
            fe.id = meta.id;
            fe.name = meta.name;
            fe.aliases = meta.aliases;
            fe.wireType = wireTypeOf<MemberT>();
            fe.valueKind = valueKindOf<MemberT>();
            fe.fieldTypeId = typeIdOf<MemberT>();
            fe.flags = meta.flags;
            entry.fields.push_back(std::move(fe));

            collectFieldMemberType<MemberT>(table, visited);
        }
    };

    template <HasTypeSchema T>
    static void collectTypeRecursive(SchemaTable& table, std::set<TypeId>& visited) {
        using U = std::remove_cvref_t<T>;
        const TypeId id = typeIdOf<U>();
        if (visited.count(id) != 0) {
            return;
        }
        visited.insert(id);

        SchemaTypeEntry entry;
        entry.typeId = id;
        entry.typeName = std::string(TypeSchema<U>::kTypeName);
        entry.version = TypeSchema<U>::kVersion;

        SchemaCollectVisitor<U> visitor(table, visited, entry);
        describeType<U>(visitor);
        table.addOrReplaceType(std::move(entry));
    }
};

} // namespace cykive
