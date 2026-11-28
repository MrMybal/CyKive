#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <vector>

#include "cykive/core/Status.h"
#include "cykive/core/Types.h"
#include "cykive/reflect/Schema.h"

namespace cykive {

class BinaryReader;
class JsonReader;

namespace detail {

template <HasTypeSchema T>
Status readStructBodyForBinaryMigration(
    BinaryReader& reader,
    std::span<const uint8_t> bodySlice,
    T& out);

template <HasTypeSchema T>
Status readStructForJsonMigration(
    JsonReader& reader,
    const void* jsonValuePtr,
    T& out);

} // namespace detail

struct MigrationEdge {
    SchemaVersion fromVersion = 0;
    SchemaVersion toVersion = 0;

    // Decode raw binary struct body into a heap-allocated FromT.
    std::function<Status(BinaryReader& reader, std::span<const uint8_t> bodySlice, std::shared_ptr<void>& outFrom)>
        decodeBinaryFrom;

    // Optional JSON decoder hook (populated when JSON migration helper is registered).
    std::function<Status(JsonReader& reader, const void* jsonValuePtr, std::shared_ptr<void>& outFrom)>
        decodeJsonFrom;

    // Execute FromT -> ToT transformation, producing heap-allocated ToT.
    std::function<Status(const void* fromObj, std::shared_ptr<void>& outTo)> migrateStep;

    // Move/copy final ToT into caller's destination T*.
    std::function<Status(const std::shared_ptr<void>& finalObj, void* dstTarget)> assignToTarget;
};

class MigrationRegistry {
public:
    MigrationRegistry() = default;

    template <HasTypeSchema FromT, HasTypeSchema ToT, typename Fn>
    Status addMigration(Fn&& fn, TypeId explicitTypeId = kInvalidTypeId) {
        const TypeId typeId = explicitTypeId != kInvalidTypeId ? explicitTypeId : typeIdOf<ToT>();
        constexpr SchemaVersion fromVer = TypeSchema<FromT>::kVersion;
        constexpr SchemaVersion toVer = TypeSchema<ToT>::kVersion;

        if (typeId == kInvalidTypeId) {
            return Status::error(ErrorCode::InvalidArgument, "Invalid TypeId for migration");
        }
        if constexpr (fromVer == toVer) {
            return Status::error(
                ErrorCode::MigrationCycleDetected,
                "Migration fromVersion cannot equal toVersion");
        }

        MigrationEdge edge;
        edge.fromVersion = fromVer;
        edge.toVersion = toVer;
        edge.decodeBinaryFrom = [](BinaryReader& reader,
                                   std::span<const uint8_t> bodySlice,
                                   std::shared_ptr<void>& outFrom) -> Status {
            auto obj = std::make_shared<FromT>();
            Status st = detail::readStructBodyForBinaryMigration<FromT>(reader, bodySlice, *obj);
            if (!st) {
                return st;
            }
            outFrom = std::static_pointer_cast<void>(obj);
            return Status::ok();
        };
        edge.migrateStep = [func = std::forward<Fn>(fn)](
                               const void* fromPtr,
                               std::shared_ptr<void>& outTo) -> Status {
            const auto* src = static_cast<const FromT*>(fromPtr);
            auto dst = std::make_shared<ToT>();
            if constexpr (std::is_same_v<std::invoke_result_t<decltype(func), const FromT&, ToT&>, Status>) {
                Status st = func(*src, *dst);
                if (!st) {
                    return st;
                }
            } else {
                func(*src, *dst);
            }
            outTo = std::static_pointer_cast<void>(dst);
            return Status::ok();
        };
        edge.assignToTarget = [](const std::shared_ptr<void>& finalObj, void* dstTarget) -> Status {
            const auto* typedFinal = static_cast<const ToT*>(finalObj.get());
            auto* dst = static_cast<ToT*>(dstTarget);
            if constexpr (std::is_copy_assignable_v<ToT>) {
                *dst = *typedFinal;
                return Status::ok();
            } else if constexpr (std::is_move_assignable_v<ToT>) {
                *dst = std::move(*const_cast<ToT*>(typedFinal));
                return Status::ok();
            } else {
                return Status::error(ErrorCode::InternalError, "Migration target type is not assignable");
            }
        };

        return registerEdge(typeId, std::move(edge));
    }

    // Attach JSON decoder to an existing (typeId, fromVersion) edge so JSON files also run the exact same chain.
    template <HasTypeSchema FromT>
    void attachJsonDecoder(TypeId explicitTypeId = kInvalidTypeId) {
        const TypeId typeId = explicitTypeId != kInvalidTypeId ? explicitTypeId : typeIdOf<FromT>();
        const SchemaVersion fromVer = TypeSchema<FromT>::kVersion;
        setJsonDecoder(
            typeId,
            fromVer,
            [](JsonReader& reader, const void* jsonValPtr, std::shared_ptr<void>& outFrom) -> Status {
                auto obj = std::make_shared<FromT>();
                Status st = detail::readStructForJsonMigration<FromT>(reader, jsonValPtr, *obj);
                if (!st) {
                    return st;
                }
                outFrom = std::static_pointer_cast<void>(obj);
                return Status::ok();
            });
    }

    // Validates all registered migration graphs for cycles and gaps.
    [[nodiscard]] Status validate() const;

    // Finds ordered migration steps from `fromVersion` to `toVersion`.
    [[nodiscard]] Result<std::vector<const MigrationEdge*>> findChain(
        TypeId typeId,
        SchemaVersion fromVersion,
        SchemaVersion toVersion) const;

    [[nodiscard]] Status executeBinaryMigration(
        TypeId typeId,
        SchemaVersion fromVersion,
        SchemaVersion toVersion,
        BinaryReader& reader,
        std::span<const uint8_t> bodySlice,
        void* outTarget) const;

    [[nodiscard]] Status executeJsonMigration(
        TypeId typeId,
        SchemaVersion fromVersion,
        SchemaVersion toVersion,
        JsonReader& reader,
        const void* jsonValuePtr,
        void* outTarget) const;

    [[nodiscard]] bool hasMigrationsFor(TypeId typeId) const;

private:
    Status registerEdge(TypeId typeId, MigrationEdge edge);
    void setJsonDecoder(
        TypeId typeId,
        SchemaVersion fromVersion,
        std::function<Status(JsonReader&, const void*, std::shared_ptr<void>&)> decoder);

    std::map<TypeId, std::vector<MigrationEdge>> edgesByType_;
};

} // namespace cykive
