#include "cykive/reflect/TypeRegistry.h"

namespace cykive {

TypeRegistry& TypeRegistry::global() {
    static TypeRegistry instance;
    return instance;
}

const TypeInfo* TypeRegistry::findByCppType(std::type_index cppType) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = typesByCppType_.find(cppType);
    return it != typesByCppType_.end() ? it->second.get() : nullptr;
}

const TypeInfo& TypeRegistry::insertTypeInfo(std::type_index cppType, TypeInfo info) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = typesByCppType_.find(cppType);
    if (it != typesByCppType_.end()) {
        // Another thread registered the same C++ type concurrently.
        return *it->second;
    }
    const TypeId id = info.typeId;
    auto ptr = std::make_unique<TypeInfo>(std::move(info));
    const TypeInfo* raw = ptr.get();
    typesByCppType_.emplace(cppType, std::move(ptr));
    allTypesById_[id].push_back(raw);

    auto canonIt = typesById_.find(id);
    if (canonIt == typesById_.end()) {
        typesById_.emplace(id, raw);
        idsByName_[raw->typeName] = id;
    } else if (raw->version > canonIt->second->version) {
        canonIt->second = raw;
        idsByName_[raw->typeName] = id;
    }
    return *raw;
}

const PolymorphicBinding* TypeRegistry::findBindingLocked(
    TypeId baseTypeId,
    TypeId derivedTypeId) const {
    auto it = polyByBase_.find(baseTypeId);
    if (it == polyByBase_.end()) {
        return nullptr;
    }
    for (const PolymorphicBinding* b : it->second) {
        if (b->derivedTypeId == derivedTypeId) {
            return b;
        }
    }
    return nullptr;
}

const PolymorphicBinding* TypeRegistry::publishBindingLocked(std::unique_ptr<PolymorphicBinding> binding) {
    const PolymorphicBinding* raw = binding.get();
    bindingStorage_.push_back(std::move(binding));
    auto& list = polyByBase_[raw->baseTypeId];
    for (auto& current : list) {
        if (current->derivedTypeId == raw->derivedTypeId) {
            // Swap the published pointer; the previous binding stays alive (and unchanged) in
            // bindingStorage_ so concurrent users holding it remain valid.
            current = raw;
            return raw;
        }
    }
    list.push_back(raw);
    return raw;
}

void TypeRegistry::registerPolymorphicBinding(const TypeInfo& derivedInfo, PolymorphicBinding binding) {
    std::lock_guard<std::mutex> lock(mutex_);
    // derivedInfo is owned by this registry (returned by registerType). Only write baseTypeId when
    // it changes, so re-registering an existing pair never mutates published TypeInfo.
    auto* mutableInfo = const_cast<TypeInfo*>(&derivedInfo);
    if (mutableInfo->baseTypeId != binding.baseTypeId) {
        mutableInfo->baseTypeId = binding.baseTypeId;
    }

    const PolymorphicBinding* existing = findBindingLocked(binding.baseTypeId, binding.derivedTypeId);
    // Keep previously attached codecs only when re-registering the same C++ Derived type: codecs of
    // another C++ type sharing the TypeId (historical version) would cast to the wrong layout.
    if (existing != nullptr && existing->derivedTypeInfo == binding.derivedTypeInfo) {
        if (!binding.binaryWrite) binding.binaryWrite = existing->binaryWrite;
        if (!binding.binaryRead) binding.binaryRead = existing->binaryRead;
        if (!binding.jsonWrite) binding.jsonWrite = existing->jsonWrite;
        if (!binding.jsonRead) binding.jsonRead = existing->jsonRead;
    }
    (void)publishBindingLocked(std::make_unique<PolymorphicBinding>(std::move(binding)));
}

void TypeRegistry::setPolymorphicBinaryCodec(
    TypeId baseTypeId,
    TypeId derivedTypeId,
    std::function<Status(BinaryWriter&, const void* basePtr)> writer,
    std::function<Status(BinaryReader&, void* basePtr)> reader) {
    std::lock_guard<std::mutex> lock(mutex_);
    const PolymorphicBinding* existing = findBindingLocked(baseTypeId, derivedTypeId);
    if (existing == nullptr) {
        return;
    }
    auto updated = std::make_unique<PolymorphicBinding>(*existing);
    updated->binaryWrite = std::move(writer);
    updated->binaryRead = std::move(reader);
    (void)publishBindingLocked(std::move(updated));
}

void TypeRegistry::setPolymorphicJsonCodec(
    TypeId baseTypeId,
    TypeId derivedTypeId,
    std::function<Status(JsonWriter&, const void* basePtr)> writer,
    std::function<Status(JsonReader&, void* basePtr)> reader) {
    std::lock_guard<std::mutex> lock(mutex_);
    const PolymorphicBinding* existing = findBindingLocked(baseTypeId, derivedTypeId);
    if (existing == nullptr) {
        return;
    }
    auto updated = std::make_unique<PolymorphicBinding>(*existing);
    updated->jsonWrite = std::move(writer);
    updated->jsonRead = std::move(reader);
    (void)publishBindingLocked(std::move(updated));
}

const TypeInfo* TypeRegistry::findById(TypeId id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = typesById_.find(id);
    return it != typesById_.end() ? it->second : nullptr;
}

const TypeInfo* TypeRegistry::findByName(std::string_view name) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto idIt = idsByName_.find(name);
    if (idIt == idsByName_.end()) {
        return nullptr;
    }
    auto it = typesById_.find(idIt->second);
    return it != typesById_.end() ? it->second : nullptr;
}

std::vector<const TypeInfo*> TypeRegistry::findAllById(TypeId id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = allTypesById_.find(id);
    if (it == allTypesById_.end()) {
        return {};
    }
    return it->second;
}

std::vector<const TypeInfo*> TypeRegistry::allTypes() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<const TypeInfo*> result;
    result.reserve(typesById_.size());
    for (const auto& [id, ptr] : typesById_) {
        result.push_back(ptr);
    }
    return result;
}

const PolymorphicBinding* TypeRegistry::findBinding(
    TypeId baseTypeId,
    TypeId derivedTypeId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return findBindingLocked(baseTypeId, derivedTypeId);
}

const PolymorphicBinding* TypeRegistry::detectDerivedBinding(
    TypeId baseTypeId,
    const void* basePtr) const {
    if (basePtr == nullptr) {
        return nullptr;
    }
    std::vector<const PolymorphicBinding*> candidates;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = polyByBase_.find(baseTypeId);
        if (it == polyByBase_.end()) {
            return nullptr;
        }
        candidates = it->second;
    }
    // Bindings are immutable after publication, so matchesBase can run without the lock.
    for (const PolymorphicBinding* b : candidates) {
        if (b->matchesBase && b->matchesBase(basePtr)) {
            return b;
        }
    }
    return nullptr;
}

std::vector<const PolymorphicBinding*> TypeRegistry::derivedBindingsOf(TypeId baseTypeId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = polyByBase_.find(baseTypeId);
    if (it == polyByBase_.end()) {
        return {};
    }
    return it->second;
}

Result<DynamicValue> TypeRegistry::getField(
    const TypeInfo& type,
    const void* obj,
    std::string_view fieldName) {
    CYKIVE_TRACE_SCOPE("CyKive.Reflection.Get");
    if (obj == nullptr) {
        return Status::error(ErrorCode::InvalidArgument, "Null object pointer");
    }
    const RuntimeFieldInfo* field = type.findFieldByName(fieldName);
    if (field == nullptr) {
        return Status::error(
            ErrorCode::UnknownType,
            "Field not found on type " + type.typeName,
            std::string(fieldName));
    }
    return field->getDynamic(obj);
}

Status TypeRegistry::setField(
    const TypeInfo& type,
    void* obj,
    std::string_view fieldName,
    const DynamicValue& value) {
    CYKIVE_TRACE_SCOPE("CyKive.Reflection.Set");
    if (obj == nullptr) {
        return Status::error(ErrorCode::InvalidArgument, "Null object pointer");
    }
    const RuntimeFieldInfo* field = type.findFieldByName(fieldName);
    if (field == nullptr) {
        return Status::error(
            ErrorCode::UnknownType,
            "Field not found on type " + type.typeName,
            std::string(fieldName));
    }
    return field->setDynamic(obj, value);
}

Result<DynamicValue> TypeRegistry::getFieldById(
    const TypeInfo& type,
    const void* obj,
    FieldId fieldId) {
    CYKIVE_TRACE_SCOPE("CyKive.Reflection.GetById");
    if (obj == nullptr) {
        return Status::error(ErrorCode::InvalidArgument, "Null object pointer");
    }
    const RuntimeFieldInfo* field = type.findFieldById(fieldId);
    if (field == nullptr) {
        return Status::error(ErrorCode::UnknownType, "FieldId not found on type " + type.typeName);
    }
    return field->getDynamic(obj);
}

Status TypeRegistry::setFieldById(
    const TypeInfo& type,
    void* obj,
    FieldId fieldId,
    const DynamicValue& value) {
    CYKIVE_TRACE_SCOPE("CyKive.Reflection.SetById");
    if (obj == nullptr) {
        return Status::error(ErrorCode::InvalidArgument, "Null object pointer");
    }
    const RuntimeFieldInfo* field = type.findFieldById(fieldId);
    if (field == nullptr) {
        return Status::error(ErrorCode::UnknownType, "FieldId not found on type " + type.typeName);
    }
    return field->setDynamic(obj, value);
}

} // namespace cykive
