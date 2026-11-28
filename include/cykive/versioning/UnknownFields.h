#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

#include "cykive/core/Types.h"

namespace cykive {

struct UnknownField {
    FieldId id = kInvalidFieldId;
    WireType wireType = WireType::Null;
    std::vector<uint8_t> rawPayload;

    [[nodiscard]] bool operator==(const UnknownField& other) const = default;
};

// Unknown (forward-compatible) fields preserved by the binary reader, in first-seen order.
// addOrReplace / find are O(1) amortized through a lazily (re)built FieldId -> position index, so
// reading a struct with tens of thousands of unknown fields stays linear (no O(n^2) CPU DoS).
// The index is validated against `fields` on every use: code that edits `fields` directly keeps
// working (a size change or a stale slot triggers a rebuild). If you change ids in place without
// changing the size, call reindex() before the next addOrReplace.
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
        index_.clear();
        indexedSize_ = 0;
    }

    void addOrReplace(UnknownField field) {
        if (indexedSize_ != fields.size()) {
            reindex();
        }
        auto it = index_.find(field.id);
        if (it != index_.end()) {
            if (it->second < fields.size() && fields[it->second].id == field.id) {
                fields[it->second] = std::move(field);
                return;
            }
            // Stale slot (fields edited directly): rebuild and retry once.
            reindex();
            it = index_.find(field.id);
            if (it != index_.end()) {
                fields[it->second] = std::move(field);
                return;
            }
        }
        index_.emplace(field.id, fields.size());
        fields.push_back(std::move(field));
        indexedSize_ = fields.size();
    }

    [[nodiscard]] const UnknownField* find(FieldId id) const noexcept {
        if (indexedSize_ == fields.size()) {
            auto it = index_.find(id);
            if (it == index_.end()) {
                return nullptr;
            }
            if (it->second < fields.size() && fields[it->second].id == id) {
                return &fields[it->second];
            }
        }
        for (const auto& f : fields) {
            if (f.id == id) {
                return &f;
            }
        }
        return nullptr;
    }

    void sortDeterministic() {
        std::stable_sort(fields.begin(), fields.end(), [](const UnknownField& a, const UnknownField& b) {
            return a.id < b.id;
        });
        reindex();
    }

    // Rebuilds the FieldId index from `fields`. If `fields` holds duplicate ids, the first one wins.
    void reindex() {
        index_.clear();
        index_.reserve(fields.size());
        for (size_t i = 0; i < fields.size(); ++i) {
            index_.emplace(fields[i].id, i);
        }
        indexedSize_ = fields.size();
    }

    [[nodiscard]] bool operator==(const UnknownFieldsBag& other) const {
        return fields == other.fields;
    }

private:
    std::unordered_map<FieldId, size_t> index_;
    size_t indexedSize_ = 0;
};

} // namespace cykive
