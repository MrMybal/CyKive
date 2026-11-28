#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace cykive {

class Arena {
public:
    // Non-owning fixed-buffer mode: strictly zero heap allocations.
    Arena(void* externalBuffer, size_t capacityBytes) noexcept
        : externalBuffer_(static_cast<uint8_t*>(externalBuffer)),
          externalCapacity_(capacityBytes),
          fixedMode_(true) {}

    // Owning growable mode: allocates chained blocks only when needed.
    explicit Arena(size_t defaultBlockSize = 64 * 1024) noexcept
        : defaultBlockSize_(defaultBlockSize > 0 ? defaultBlockSize : 4096),
          fixedMode_(false) {}

    Arena(const Arena&) = delete;
    Arena& operator=(const Arena&) = delete;

    // Moving transfers the external buffer (fixed mode) or the owned blocks (growable mode) to the
    // destination. The source keeps its mode but is left empty: a moved-from fixed arena has no
    // buffer (allocate() returns nullptr), a moved-from growable arena owns no blocks. The buffer
    // is never shared by two arenas.
    Arena(Arena&& other) noexcept
        : externalBuffer_(std::exchange(other.externalBuffer_, nullptr)),
          externalCapacity_(std::exchange(other.externalCapacity_, size_t{0})),
          externalOffset_(std::exchange(other.externalOffset_, size_t{0})),
          blocks_(std::move(other.blocks_)),
          currentBlockIndex_(std::exchange(other.currentBlockIndex_, size_t{0})),
          defaultBlockSize_(other.defaultBlockSize_),
          totalUsed_(std::exchange(other.totalUsed_, size_t{0})),
          totalCapacity_(std::exchange(other.totalCapacity_, size_t{0})),
          heapAllocations_(std::exchange(other.heapAllocations_, size_t{0})),
          fixedMode_(other.fixedMode_) {
        other.blocks_.clear();
    }

    Arena& operator=(Arena&& other) noexcept {
        if (this != &other) {
            externalBuffer_ = std::exchange(other.externalBuffer_, nullptr);
            externalCapacity_ = std::exchange(other.externalCapacity_, size_t{0});
            externalOffset_ = std::exchange(other.externalOffset_, size_t{0});
            blocks_ = std::move(other.blocks_);
            other.blocks_.clear();
            currentBlockIndex_ = std::exchange(other.currentBlockIndex_, size_t{0});
            defaultBlockSize_ = other.defaultBlockSize_;
            totalUsed_ = std::exchange(other.totalUsed_, size_t{0});
            totalCapacity_ = std::exchange(other.totalCapacity_, size_t{0});
            heapAllocations_ = std::exchange(other.heapAllocations_, size_t{0});
            fixedMode_ = other.fixedMode_;
        }
        return *this;
    }

    [[nodiscard]] void* allocate(size_t bytes, size_t alignment = alignof(std::max_align_t)) {
        if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
            return nullptr;
        }
        if (bytes == 0) {
            bytes = 1;
        }

        if (fixedMode_) {
            return allocateFromBuffer(
                externalBuffer_, externalCapacity_, externalOffset_, bytes, alignment);
        }

        if (currentBlockIndex_ < blocks_.size()) {
            auto& block = blocks_[currentBlockIndex_];
            if (void* p = allocateFromBuffer(
                    block.data.get(), block.capacity, block.offset, bytes, alignment)) {
                totalUsed_ += bytes;
                return p;
            }
            // Try advancing into already-allocated next blocks (after reset()).
            for (size_t i = currentBlockIndex_ + 1; i < blocks_.size(); ++i) {
                auto& next = blocks_[i];
                if (void* p = allocateFromBuffer(
                        next.data.get(), next.capacity, next.offset, bytes, alignment)) {
                    currentBlockIndex_ = i;
                    totalUsed_ += bytes;
                    return p;
                }
            }
        }

        if (bytes > (static_cast<size_t>(-1) - alignment)) {
            return nullptr;
        }
        const size_t minBlock = bytes + alignment;
        const size_t blockSize = minBlock > defaultBlockSize_ ? minBlock : defaultBlockSize_;
        Block newBlock;
        newBlock.data = std::make_unique<uint8_t[]>(blockSize);
        newBlock.capacity = blockSize;
        newBlock.offset = 0;
        ++heapAllocations_;
        totalCapacity_ += blockSize;

        void* p = allocateFromBuffer(
            newBlock.data.get(), newBlock.capacity, newBlock.offset, bytes, alignment);
        blocks_.push_back(std::move(newBlock));
        currentBlockIndex_ = blocks_.size() - 1;
        if (p != nullptr) {
            totalUsed_ += bytes;
        }
        return p;
    }

    template <typename T, typename... Args>
    [[nodiscard]] T* create(Args&&... args) {
        static_assert(std::is_trivially_destructible_v<T>,
                      "Arena::create only supports trivially destructible types");
        void* mem = allocate(sizeof(T), alignof(T));
        if (mem == nullptr) {
            return nullptr;
        }
        return ::new (mem) T(std::forward<Args>(args)...);
    }

    template <typename T>
    [[nodiscard]] std::span<T> allocateArray(size_t count) {
        static_assert(std::is_trivially_copyable_v<T>,
                      "Arena::allocateArray requires trivially copyable types");
        if (count == 0) {
            return {};
        }
        if (count > (static_cast<size_t>(-1) / sizeof(T))) {
            return {};
        }
        void* mem = allocate(count * sizeof(T), alignof(T));
        if (mem == nullptr) {
            return {};
        }
        return std::span<T>(static_cast<T*>(mem), count);
    }

    [[nodiscard]] std::string_view copyString(std::string_view sv) {
        if (sv.empty()) {
            return {};
        }
        void* mem = allocate(sv.size(), 1);
        if (mem == nullptr) {
            return {};
        }
        std::memcpy(mem, sv.data(), sv.size());
        return std::string_view(static_cast<const char*>(mem), sv.size());
    }

    void reset() noexcept {
        if (fixedMode_) {
            externalOffset_ = 0;
            return;
        }
        for (auto& block : blocks_) {
            block.offset = 0;
        }
        currentBlockIndex_ = 0;
        totalUsed_ = 0;
    }

    [[nodiscard]] size_t bytesUsed() const noexcept {
        return fixedMode_ ? externalOffset_ : totalUsed_;
    }

    [[nodiscard]] size_t bytesCapacity() const noexcept {
        return fixedMode_ ? externalCapacity_ : totalCapacity_;
    }

    [[nodiscard]] size_t heapAllocations() const noexcept {
        return heapAllocations_;
    }

    [[nodiscard]] bool isFixedMode() const noexcept {
        return fixedMode_;
    }

private:
    struct Block {
        std::unique_ptr<uint8_t[]> data;
        size_t capacity = 0;
        size_t offset = 0;
    };

    static void* allocateFromBuffer(
        uint8_t* base,
        size_t capacity,
        size_t& offset,
        size_t bytes,
        size_t alignment) noexcept {
        if (base == nullptr) {
            return nullptr;
        }
        const uintptr_t baseAddr = reinterpret_cast<uintptr_t>(base);
        const uintptr_t curAddr = baseAddr + offset;
        const uintptr_t alignMask = static_cast<uintptr_t>(alignment - 1);
        if (curAddr > static_cast<uintptr_t>(-1) - alignMask) {
            return nullptr;
        }
        const uintptr_t alignedAddr = (curAddr + alignMask) & ~alignMask;
        const size_t alignedOffset = static_cast<size_t>(alignedAddr - baseAddr);
        if (alignedOffset > capacity || bytes > capacity - alignedOffset) {
            return nullptr;
        }
        offset = alignedOffset + bytes;
        return reinterpret_cast<void*>(alignedAddr);
    }

    uint8_t* externalBuffer_ = nullptr;
    size_t externalCapacity_ = 0;
    size_t externalOffset_ = 0;

    std::vector<Block> blocks_;
    size_t currentBlockIndex_ = 0;
    size_t defaultBlockSize_ = 64 * 1024;
    size_t totalUsed_ = 0;
    size_t totalCapacity_ = 0;
    size_t heapAllocations_ = 0;
    bool fixedMode_ = false;
};

} // namespace cykive
