#include "cykive/reflect/TypeRegistry.h"

namespace cykive {

TypeRegistry& TypeRegistry::global() {
    static TypeRegistry instance;
    return instance;
}

const TypeInfo& TypeRegistry::insertTypeInfo(TypeInfo info) {
    std::lock_guard<std::mutex> lock(mutex_);
    const TypeId id = info.typeId;
    auto it = typesById_.find(id);
    if (it != typesById_.end()) {
        return *it->second;
    }
    idsByName_[info.typeName] = id;
    auto ptr = std::make_unique<TypeInfo>(std::move(info));
    const TypeInfo& ref = *ptr;
    typesById_.emplace(id, std::move(ptr));
    return ref;
}

void TypeRegistry::registerPolymorphicBinding(PolymorphicBinding binding) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto typeIt = typesById_.find(binding.derivedTypeId);
    if (typeIt != typesById_.end()) {
        typeIt->second->baseTypeId = binding.baseTypeId;
    }

    auto& list = polyByBase_[binding.baseTypeId];
    for (auto& existing : list) {
        if (existing->derivedTypeId == binding.derivedTypeId) {
            if (!binding.binaryWrite) binding.binaryWrite = existing->binaryWrite;
            if (!binding.binaryRead) binding.binaryRead = existing->binaryRead;
            if (!binding.jsonWrite) binding.jsonWrite = existing->jsonWrite;
            if (!binding.jsonRead) binding.jsonRead = existing->jsonRead;
            *existing = std::move(binding);
            return;
        }
    }
    list.push_back(std::make_unique<PolymorphicBinding>(std::move(binding)));
}

void TypeRegistry::setPolymorphicBinaryCodec(
    TypeId baseTypeId,
    TypeId derivedTypeId,
    std::function<Status(BinaryWriter&, const void* basePtr)> writer,
    std::function<Status(BinaryReader&, void* basePtr)> reader) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = polyByBase_.find(baseTypeId);
    if (it == polyByBase_.end()) {
        return;
    }
    for (auto& b : it->second) {
        if (b->derivedTypeId == derivedTypeId) {
            b->binaryWrite = std::move(writer);
            b->binaryRead = std::move(reader);
            return;
        }
    }
}

void TypeRegistry::setPolymorphicJsonCodec(
    TypeId baseTypeId,
    TypeId derivedTypeId,
    std::function<Status(JsonWriter&, const void* basePtr)> writer,
    std::function<Status(JsonReader&, void* basePtr)> reader) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = polyByBase_.find(baseTypeId);
    if (it == polyByBase_.end()) {
        return;
    }
    for (auto& b : it->second) {
        if (b->derivedTypeId == derivedTypeId) {
            b->jsonWrite = std::move(writer);
            b->jsonRead = std::move(reader);
            return;
        }
    }
}

const TypeInfo* TypeRegistry::findById(TypeId id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = typesById_.find(id);
    return it != typesById_.end() ? it->second.get() : nullptr;
}

const TypeInfo* TypeRegistry::findByName(std::string_view name) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto idIt = idsByName_.find(name);
    if (idIt == idsByName_.end()) {
        return nullptr;
    }
    auto it = typesById_.find(idIt->second);
    return it != typesById_.end() ? it->second.get() : nullptr;
}

std::vector<const TypeInfo*> TypeRegistry::allTypes() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<const TypeInfo*> result;
    result.reserve(typesById_.size());
    for (const auto& [id, ptr] : typesById_) {
        result.push_back(ptr.get());
    }
    return result;
}

const PolymorphicBinding* TypeRegistry::findBinding(
    TypeId baseTypeId,
    TypeId derivedTypeId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = polyByBase_.find(baseTypeId);
    if (it == polyByBase_.end()) {
        return nullptr;
    }
    for (const auto& b : it->second) {
        if (b->derivedTypeId == derivedTypeId) {
            return b.get();
        }
    }
    return nullptr;
}

const PolymorphicBinding* TypeRegistry::detectDerivedBinding(
    TypeId baseTypeId,
    const void* basePtr) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (basePtr == nullptr) {
        return nullptr;
    }
    auto it = polyByBase_.find(baseTypeId);
    if (it == polyByBase_.end()) {
        return nullptr;
    }
    for (const auto& b : it->second) {
        if (b->matchesBase && b->matchesBase(basePtr)) {
            return b.get();
        }
    }
    return nullptr;
}

std::vector<const PolymorphicBinding*> TypeRegistry::derivedBindingsOf(TypeId baseTypeId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<const PolymorphicBinding*> out;
    auto it = polyByBase_.find(baseTypeId);
    if (it == polyByBase_.end()) {
        return out;
    }
    out.reserve(it->second.size());
    for (const auto& b : it->second) {
        out.push_back(b.get());
    }
    return out;
}

Result<DynamicValue> TypeRegistry::getField(
    const TypeInfo& type,
    const void* obj,
    std::string_view fieldName) {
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
