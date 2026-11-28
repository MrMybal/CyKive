#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include "cykive/core/Types.h"

namespace cykive {

struct UnknownField {
    FieldId id = kInvalidFieldId;
    WireType wireType = WireType::Null;
    std::vector<uint8_t> rawPayload;

    [[nodiscard]] bool operator==(const UnknownField& other) const = default;
};

struct UnknownFieldsBag {
    std::vector<UnknownField> fields;

    [[nodiscard]] bool empty() const noexcept {
        return fields.empty();
    }

    [[nodiscard]] size_t size() const noexcept {
        return fields.size();
    }

    void clear() noexcept {
        fields.clear();
    }

    void addOrReplace(UnknownField field) {
        for (auto& existing : fields) {
            if (existing.id == field.id) {
                existing = std::move(field);
                return;
            }
        }
        fields.push_back(std::move(field));
    }

    [[nodiscard]] const UnknownField* find(FieldId id) const noexcept {
        for (const auto& f : fields) {
            if (f.id == id) {
                return &f;
            }
        }
        return nullptr;
    }

    void sortDeterministic() {
        std::sort(fields.begin(), fields.end(), [](const UnknownField& a, const UnknownField& b) {
            return a.id < b.id;
        });
    }

    [[nodiscard]] bool operator==(const UnknownFieldsBag& other) const = default;
};

} // namespace cykive
