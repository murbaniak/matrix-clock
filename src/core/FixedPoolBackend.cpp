#include "FixedPoolBackend.h"

#include <limits>

constexpr FixedPoolBackend::Pool FixedPoolBackend::Pools[];

void* FixedPoolBackend::allocate(size_t size, size_t alignment, PayloadCapacity capacity) noexcept {
    const std::lock_guard<Mutex> lock(mutex_);
    if (allocationAttempts_ != std::numeric_limits<uint32_t>::max()) {
        ++allocationAttempts_;
    }

    const bool lifecycle = capacity == PayloadCapacity::Lifecycle;
    if (size != 0 && alignment != 0 && alignment <= Alignment &&
        (alignment & (alignment - 1)) == 0 &&
        (lifecycle || capacity == PayloadCapacity::Ordinary)) {
        size_t offset = 0;
        size_t index = 0;
        for (const auto& pool : Pools) {
            const size_t blockStride = stride(pool);
            if (size <= pool.size) {
                const size_t begin = lifecycle ? 0 : pool.lifecycleCount;
                const size_t end = lifecycle ? pool.lifecycleCount : pool.count;
                for (size_t slot = begin; slot < end; ++slot) {
                    if (occupied_[index + slot]) {
                        continue;
                    }
                    occupied_[index + slot] = true;
                    allocatedBytes_ += blockStride;
                    if (allocatedBytes_ > peakAllocatedBytes_) {
                        peakAllocatedBytes_ = allocatedBytes_;
                    }
                    return storage_ + offset + slot * blockStride;
                }
            }
            offset += pool.count * blockStride;
            index += pool.count;
        }
    }

    if (allocationFailures_ != std::numeric_limits<uint32_t>::max()) {
        ++allocationFailures_;
    }
    return nullptr;
}

void FixedPoolBackend::deallocate(void* storage, size_t, size_t, PayloadCapacity capacity) noexcept {
    const bool lifecycle = capacity == PayloadCapacity::Lifecycle;
    if (!storage || (!lifecycle && capacity != PayloadCapacity::Ordinary)) {
        return;
    }

    const std::lock_guard<Mutex> lock(mutex_);
    size_t offset = 0;
    size_t index = 0;
    for (const auto& pool : Pools) {
        const size_t blockStride = stride(pool);
        const size_t begin = lifecycle ? 0 : pool.lifecycleCount;
        const size_t end = lifecycle ? pool.lifecycleCount : pool.count;
        for (size_t slot = begin; slot < end; ++slot) {
            if (storage == storage_ + offset + slot * blockStride) {
                if (occupied_[index + slot]) {
                    occupied_[index + slot] = false;
                    allocatedBytes_ -= blockStride;
                }
                return;
            }
        }
        offset += pool.count * blockStride;
        index += pool.count;
    }
}

PayloadAllocationBackend::Statistics FixedPoolBackend::statistics() const noexcept {
    const std::lock_guard<Mutex> lock(mutex_);
    size_t largest = 0;
    size_t index = 0;
    for (const auto& pool : Pools) {
        for (size_t slot = 0; slot < pool.count; ++slot) {
            if (!occupied_[index + slot]) {
                largest = pool.size;
                break;
            }
        }
        index += pool.count;
    }
    return {allocatedBytes_, peakAllocatedBytes_, largest, allocationAttempts_, allocationFailures_};
}
