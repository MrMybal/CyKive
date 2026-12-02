#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "cykive/core/Trace.h"

namespace cykive {

enum class ErrorCode : uint32_t {
    Ok = 0,
    InvalidArgument,
    InvalidFormat,
    InvalidMagic,
    UnsupportedVersion,
    ChecksumMismatch,
    UnexpectedEof,
    LimitExceeded,
    DepthLimitExceeded,
    AllocationLimitExceeded,
    TypeMismatch,
    UnknownType,
    MigrationNotFound,
    MigrationCycleDetected,
    MigrationGapDetected,
    CompressionError,
    JsonParseError,
    DeltaIncompatible,
    IoError,
    InternalError
};

[[nodiscard]] constexpr std::string_view errorCodeName(ErrorCode code) noexcept {
    switch (code) {
        case ErrorCode::Ok: return "Ok";
        case ErrorCode::InvalidArgument: return "InvalidArgument";
        case ErrorCode::InvalidFormat: return "InvalidFormat";
        case ErrorCode::InvalidMagic: return "InvalidMagic";
        case ErrorCode::UnsupportedVersion: return "UnsupportedVersion";
        case ErrorCode::ChecksumMismatch: return "ChecksumMismatch";
        case ErrorCode::UnexpectedEof: return "UnexpectedEof";
        case ErrorCode::LimitExceeded: return "LimitExceeded";
        case ErrorCode::DepthLimitExceeded: return "DepthLimitExceeded";
        case ErrorCode::AllocationLimitExceeded: return "AllocationLimitExceeded";
        case ErrorCode::TypeMismatch: return "TypeMismatch";
        case ErrorCode::UnknownType: return "UnknownType";
        case ErrorCode::MigrationNotFound: return "MigrationNotFound";
        case ErrorCode::MigrationCycleDetected: return "MigrationCycleDetected";
        case ErrorCode::MigrationGapDetected: return "MigrationGapDetected";
        case ErrorCode::CompressionError: return "CompressionError";
        case ErrorCode::JsonParseError: return "JsonParseError";
        case ErrorCode::DeltaIncompatible: return "DeltaIncompatible";
        case ErrorCode::IoError: return "IoError";
        case ErrorCode::InternalError: return "InternalError";
    }
    return "Unknown";
}

class FieldPath {
public:
    struct Segment {
        std::string name;
        size_t index = 0;
        bool isIndex = false;
    };

    void pushField(std::string_view fieldName) {
        segments_.push_back(Segment{std::string(fieldName), 0, false});
    }

    void pushIndex(size_t index) {
        segments_.push_back(Segment{{}, index, true});
    }

    void pop() {
        if (!segments_.empty()) {
            segments_.pop_back();
        }
    }

    void clear() noexcept {
        segments_.clear();
    }

    [[nodiscard]] bool empty() const noexcept {
        return segments_.empty();
    }

    [[nodiscard]] size_t depth() const noexcept {
        return segments_.size();
    }

    [[nodiscard]] std::string format() const {
        std::string out;
        for (const auto& seg : segments_) {
            if (seg.isIndex) {
                out.push_back('[');
                out.append(std::to_string(seg.index));
                out.push_back(']');
            } else {
                if (!out.empty()) {
                    out.push_back('.');
                }
                out.append(seg.name);
            }
        }
        return out;
    }

private:
    std::vector<Segment> segments_;
};

class FieldPathScope {
public:
    FieldPathScope(FieldPath& path, std::string_view fieldName) : path_(&path) {
        path_->pushField(fieldName);
    }

    FieldPathScope(FieldPath& path, size_t index) : path_(&path) {
        path_->pushIndex(index);
    }

    ~FieldPathScope() {
        if (path_ != nullptr) {
            path_->pop();
        }
    }

    FieldPathScope(const FieldPathScope&) = delete;
    FieldPathScope& operator=(const FieldPathScope&) = delete;

private:
    FieldPath* path_ = nullptr;
};

struct Status {
    ErrorCode code = ErrorCode::Ok;
    std::string message;
    std::string path;

    [[nodiscard]] static Status ok() {
        return Status{};
    }

    [[nodiscard]] static Status error(
        ErrorCode code,
        std::string message,
        std::string path = {}) {
        CYKIVE_TRACE_ERROR(message.c_str());
        return Status{code, std::move(message), std::move(path)};
    }

    [[nodiscard]] static Status error(
        ErrorCode code,
        std::string message,
        const FieldPath& fieldPath) {
        CYKIVE_TRACE_ERROR(message.c_str());
        return Status{code, std::move(message), fieldPath.format()};
    }

    [[nodiscard]] bool isOk() const noexcept {
        return code == ErrorCode::Ok;
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return isOk();
    }

    [[nodiscard]] std::string toString() const {
        if (isOk()) {
            return "Ok";
        }
        std::string out(errorCodeName(code));
        if (!path.empty()) {
            out.append(" at ");
            out.append(path);
        }
        if (!message.empty()) {
            out.append(": ");
            out.append(message);
        }
        return out;
    }
};

// Lazy error-path helpers: hot paths do not maintain a FieldPath; instead each enclosing field
// or index prepends its segment to Status::path while an error unwinds. The resulting string
// matches FieldPath::format() ("a.b[3].c").
inline void prependStatusPathField(Status& st, std::string_view name) {
    std::string& p = st.path;
    if (p.empty()) {
        p.assign(name);
    } else if (p.front() == '[') {
        p.insert(0, name);
    } else {
        p.insert(0, 1, '.');
        p.insert(0, name);
    }
}

inline void prependStatusPathIndex(Status& st, size_t index) {
    std::string seg = "[" + std::to_string(index) + "]";
    std::string& p = st.path;
    if (!p.empty() && p.front() != '[') {
        seg.push_back('.');
    }
    p.insert(0, seg);
}

template <typename T>
class Result {
public:
    Result(const T& value) : value_(value), status_(Status::ok()) {}
    Result(T&& value) : value_(std::move(value)), status_(Status::ok()) {}
    Result(Status status) : value_(std::nullopt), status_(std::move(status)) {}

    [[nodiscard]] bool isOk() const noexcept {
        return status_.isOk() && value_.has_value();
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return isOk();
    }

    [[nodiscard]] const Status& status() const noexcept {
        return status_;
    }

    [[nodiscard]] T& value() & {
        return *value_;
    }

    [[nodiscard]] const T& value() const& {
        return *value_;
    }

    [[nodiscard]] T value() && {
        return std::move(*value_);
    }

private:
    std::optional<T> value_;
    Status status_;
};

} // namespace cykive
