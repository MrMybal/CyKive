#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "cykive/core/Status.h"
#include "cykive/core/Types.h"
#include "cykive/reflect/FieldMeta.h"
#include "cykive/reflect/Schema.h"
#include "cykive/reflect/StlAdapters.h"

namespace cykive {

class BinaryWriter;
class BinaryReader;
class JsonWriter;
class JsonReader;

struct RuntimeFieldInfo {
    FieldMeta meta;
    std::function<Result<DynamicValue>(const void* obj)> getDynamic;
    std::function<Status(void* obj, const DynamicValue& value)> setDynamic;
    std::function<void*(void* obj)> mutablePtr;
    std::function<const void*(const void* obj)> constPtr;
};

struct PolymorphicBinding {
    TypeId baseTypeId = kInvalidTypeId;
    TypeId derivedTypeId = kInvalidTypeId;
    // Detect whether a Base* points to this exact Derived type without typeid().name().
    std::function<bool(const void* basePtr)> matchesBase;
    // Convert Base* <-> Derived*.
    std::function<const void*(const void* basePtr)> toDerivedConst;
    std::function<void*(void* basePtr)> toDerivedMutable;
    std::function<void*(void* derivedPtr)> toBaseMutable;
    // Construct Derived and return as erased owning Base pointer.
    std::function<std::shared_ptr<void>()> createSharedAsBase;
    std::function<void*()> createRawAsBase;
    std::function<void(void*)> deleteRawBase;
    // Optional codec hooks registered by binary/json layers when needed.
    std::function<Status(BinaryWriter&, const void* basePtr)> binaryWrite;
    std::function<Status(BinaryReader&, void* basePtr)> binaryRead;
    std::function<Status(JsonWriter&, const void* basePtr)> jsonWrite;
    std::function<Status(JsonReader&, void* basePtr)> jsonRead;
};

struct TypeInfo {
    TypeId typeId = kInvalidTypeId;
    std::string typeName;
    SchemaVersion version = 1;
    size_t sizeBytes = 0;
    size_t alignmentBytes = 0;
    TypeId baseTypeId = kInvalidTypeId;
    bool isPolymorphic = false;
    std::vector<RuntimeFieldInfo> fields;
    std::function<std::shared_ptr<void>()> createShared;

    [[nodiscard]] const RuntimeFieldInfo* findFieldByName(std::string_view name) const noexcept {
        for (const auto& f : fields) {
            if (f.meta.matchesNameOrAlias(name)) {
                return &f;
            }
        }
        return nullptr;
    }

    [[nodiscard]] const RuntimeFieldInfo* findFieldById(FieldId id) const noexcept {
        for (const auto& f : fields) {
            if (f.meta.id == id) {
                return &f;
            }
        }
        return nullptr;
    }
};

class TypeRegistry {
public:
    static TypeRegistry& global();

    TypeRegistry() = default;

    template <HasTypeSchema T>
    const TypeInfo& registerType() {
        using U = std::remove_cvref_t<T>;
        const TypeId id = typeIdOf<U>();
        if (const TypeInfo* existing = findById(id)) {
            return *existing;
        }

        TypeInfo info;
        info.typeId = id;
        info.typeName = std::string(TypeSchema<U>::kTypeName);
        info.version = TypeSchema<U>::kVersion;
        info.sizeBytes = sizeof(U);
        info.alignmentBytes = alignof(U);
        info.isPolymorphic = std::is_polymorphic_v<U>;

        if constexpr (std::is_default_constructible_v<U>) {
            info.createShared = []() -> std::shared_ptr<void> {
                return std::make_shared<U>();
            };
        }

        FieldCollector<U> collector(info);
        describeType<U>(collector);

        return insertTypeInfo(std::move(info));
    }

    template <typename Base, HasTypeSchema Derived>
    const TypeInfo& registerDerived(std::string_view baseTypeName = {}) {
        static_assert(std::is_base_of_v<Base, Derived>, "Derived must inherit from Base");
        static_assert(std::is_default_constructible_v<Derived>,
                      "Polymorphic derived type must be default constructible");

        const TypeInfo& derivedInfo = registerType<Derived>();

        TypeId baseId = kInvalidTypeId;
        if constexpr (HasTypeSchema<Base>) {
            registerType<Base>();
            baseId = typeIdOf<Base>();
        } else {
            baseId = typeIdFromName(baseTypeName);
        }

        PolymorphicBinding binding;
        binding.baseTypeId = baseId;
        binding.derivedTypeId = derivedInfo.typeId;
        if constexpr (HasVirtualTypeId<Base>) {
            binding.matchesBase = [derivedId = derivedInfo.typeId](const void* basePtr) -> bool {
                if (basePtr == nullptr) {
                    return false;
                }
                const auto* b = static_cast<const Base*>(basePtr);
                return b->cykiveTypeId() == derivedId;
            };
        } else if constexpr (std::is_polymorphic_v<Base>) {
            binding.matchesBase = [](const void* basePtr) -> bool {
                if (basePtr == nullptr) {
                    return false;
                }
                const auto* b = static_cast<const Base*>(basePtr);
                return dynamic_cast<const Derived*>(b) != nullptr;
            };
        } else {
            binding.matchesBase = [](const void*) -> bool { return false; };
        }
        binding.toDerivedConst = [](const void* basePtr) -> const void* {
            const auto* b = static_cast<const Base*>(basePtr);
            if constexpr (std::is_polymorphic_v<Base>) {
                return static_cast<const void*>(dynamic_cast<const Derived*>(b));
            } else {
                return static_cast<const void*>(static_cast<const Derived*>(b));
            }
        };
        binding.toDerivedMutable = [](void* basePtr) -> void* {
            auto* b = static_cast<Base*>(basePtr);
            if constexpr (std::is_polymorphic_v<Base>) {
                return static_cast<void*>(dynamic_cast<Derived*>(b));
            } else {
                return static_cast<void*>(static_cast<Derived*>(b));
            }
        };
        binding.toBaseMutable = [](void* derivedPtr) -> void* {
            auto* d = static_cast<Derived*>(derivedPtr);
            return static_cast<void*>(static_cast<Base*>(d));
        };
        binding.createSharedAsBase = []() -> std::shared_ptr<void> {
            std::shared_ptr<Base> ptr = std::make_shared<Derived>();
            return std::static_pointer_cast<void>(ptr);
        };
        binding.createRawAsBase = []() -> void* {
            Base* b = new Derived();
            return static_cast<void*>(b);
        };
        binding.deleteRawBase = [](void* raw) {
            delete static_cast<Base*>(raw);
        };

        registerPolymorphicBinding(std::move(binding));
        return *findById(derivedInfo.typeId);
    }

    // Attach codec callbacks for a previously registered (Base, Derived) polymorphic pair.
    void setPolymorphicBinaryCodec(
        TypeId baseTypeId,
        TypeId derivedTypeId,
        std::function<Status(BinaryWriter&, const void* basePtr)> writer,
        std::function<Status(BinaryReader&, void* basePtr)> reader);

    void setPolymorphicJsonCodec(
        TypeId baseTypeId,
        TypeId derivedTypeId,
        std::function<Status(JsonWriter&, const void* basePtr)> writer,
        std::function<Status(JsonReader&, void* basePtr)> reader);

    [[nodiscard]] const TypeInfo* findById(TypeId id) const;
    [[nodiscard]] const TypeInfo* findByName(std::string_view name) const;
    [[nodiscard]] std::vector<const TypeInfo*> allTypes() const;

    [[nodiscard]] const PolymorphicBinding* findBinding(TypeId baseTypeId, TypeId derivedTypeId) const;
    [[nodiscard]] const PolymorphicBinding* detectDerivedBinding(
        TypeId baseTypeId,
        const void* basePtr) const;
    [[nodiscard]] std::vector<const PolymorphicBinding*> derivedBindingsOf(TypeId baseTypeId) const;

    template <typename Base>
    [[nodiscard]] std::unique_ptr<Base> createUniqueDerived(
        TypeId derivedTypeId,
        TypeId baseTypeId = typeIdOf<Base>()) const {
        const auto* binding = findBinding(baseTypeId, derivedTypeId);
        if (binding == nullptr || !binding->createRawAsBase) {
            return nullptr;
        }
        return std::unique_ptr<Base>(static_cast<Base*>(binding->createRawAsBase()));
    }

    template <typename Base>
    [[nodiscard]] std::shared_ptr<Base> createSharedDerived(
        TypeId derivedTypeId,
        TypeId baseTypeId = typeIdOf<Base>()) const {
        const auto* binding = findBinding(baseTypeId, derivedTypeId);
        if (binding == nullptr || !binding->createSharedAsBase) {
            return nullptr;
        }
        return std::static_pointer_cast<Base>(binding->createSharedAsBase());
    }

    // Dynamic field access for inspectors (CyUI / CyGameSDK / CyMCPSDK).
    [[nodiscard]] static Result<DynamicValue> getField(
        const TypeInfo& type,
        const void* obj,
        std::string_view fieldName);

    [[nodiscard]] static Status setField(
        const TypeInfo& type,
        void* obj,
        std::string_view fieldName,
        const DynamicValue& value);

    [[nodiscard]] static Result<DynamicValue> getFieldById(
        const TypeInfo& type,
        const void* obj,
        FieldId fieldId);

    [[nodiscard]] static Status setFieldById(
        const TypeInfo& type,
        void* obj,
        FieldId fieldId,
        const DynamicValue& value);

private:
    template <typename T>
    class FieldCollector : public SchemaVisitorBase<FieldCollector<T>> {
    public:
        explicit FieldCollector(TypeInfo& info) : info_(info) {}

        template <typename Owner, typename MemberT>
        void onField(FieldMeta& meta, MemberT Owner::* ptr, const MemberT* /*defaultVal*/) {
            meta.valueKind = valueKindOf<MemberT>();
            meta.wireType = wireTypeOf<MemberT>();
            meta.fieldTypeId = typeIdOf<MemberT>();

            RuntimeFieldInfo rf;
            rf.meta = meta;
            rf.getDynamic = [ptr](const void* obj) -> Result<DynamicValue> {
                const auto* typed = static_cast<const Owner*>(obj);
                return toDynamicValue(typed->*ptr);
            };
            rf.setDynamic = [ptr](void* obj, const DynamicValue& value) -> Status {
                auto* typed = static_cast<Owner*>(obj);
                return fromDynamicValue(value, typed->*ptr);
            };
            rf.mutablePtr = [ptr](void* obj) -> void* {
                auto* typed = static_cast<Owner*>(obj);
                return static_cast<void*>(&(typed->*ptr));
            };
            rf.constPtr = [ptr](const void* obj) -> const void* {
                const auto* typed = static_cast<const Owner*>(obj);
                return static_cast<const void*>(&(typed->*ptr));
            };
            info_.fields.push_back(std::move(rf));
        }

    private:
        TypeInfo& info_;
    };

    const TypeInfo& insertTypeInfo(TypeInfo info);
    void registerPolymorphicBinding(PolymorphicBinding binding);

    mutable std::mutex mutex_;
    std::map<TypeId, std::unique_ptr<TypeInfo>> typesById_;
    std::map<std::string, TypeId, std::less<>> idsByName_;
    std::map<TypeId, std::vector<std::unique_ptr<PolymorphicBinding>>> polyByBase_;
};

} // namespace cykive
