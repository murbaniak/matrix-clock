#include "ManagedHeapBackend.h"

#include <algorithm>
#include <limits>

#if defined(ESP_PLATFORM)
#include <esp_heap_caps.h>
#endif

namespace {
#if defined(ESP_PLATFORM)
constexpr uint32_t HeapCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
#endif

void* allocateHeap(size_t size, size_t alignment) noexcept {
#if defined(ESP_PLATFORM)
    return heap_caps_aligned_alloc(alignment, size, HeapCaps);
#else
    return ::operator new(size, static_cast<std::align_val_t>(alignment), std::nothrow);
#endif
}

void freeHeap(void* storage, size_t alignment) noexcept {
#if defined(ESP_PLATFORM)
    (void)alignment;
    heap_caps_free(storage);
#else
    ::operator delete(storage, static_cast<std::align_val_t>(alignment));
#endif
}
} // namespace

size_t ManagedHeapBackend::effectiveAlignment(size_t alignment) noexcept {
    return alignment < Alignment ? Alignment : alignment;
}

size_t ManagedHeapBackend::chargedSize(size_t size, size_t alignment) noexcept {
    const size_t mask = effectiveAlignment(alignment) - 1;
    return (size + mask) & ~mask;
}

void ManagedHeapBackend::rejectLocked() noexcept {
    if (allocationFailures_ != std::numeric_limits<uint32_t>::max()) {
        ++allocationFailures_;
    }
}

void ManagedHeapBackend::accountLocked(size_t charge) noexcept {
    allocatedBytes_ += charge;
    peakAllocatedBytes_ = std::max(peakAllocatedBytes_, allocatedBytes_);
}

void* ManagedHeapBackend::allocateLifecycleLocked(size_t size, size_t alignment) noexcept {
    if (alignment <= Alignment) {
        void* blocks[] = {lifecycleSmall_, lifecycleLarge_};
        const size_t capacities[] = {sizeof(lifecycleSmall_), sizeof(lifecycleLarge_)};
        for (size_t i = 0; i < 2; ++i) {
            if (lifecycle_[i].size == 0 && size <= capacities[i]) {
                lifecycle_[i].size = static_cast<uint16_t>(size);
                lifecycle_[i].alignment = static_cast<uint8_t>(alignment);
                accountLocked(capacities[i]);
                return blocks[i];
            }
        }
    }
    rejectLocked();
    return nullptr;
}

void* ManagedHeapBackend::allocate(size_t size, size_t alignment, PayloadCapacity capacity) noexcept {
    Record* record = nullptr;
    size_t charge = 0;
    {
        const std::lock_guard<Mutex> lock(mutex_);
        if (allocationAttempts_ != std::numeric_limits<uint32_t>::max()) {
            ++allocationAttempts_;
        }
        if (size == 0 || alignment == 0 || (alignment & (alignment - 1)) != 0) {
            rejectLocked();
            return nullptr;
        }
        if (capacity == PayloadCapacity::Lifecycle) {
            return allocateLifecycleLocked(size, alignment);
        }
        if (capacity != PayloadCapacity::Ordinary || size > MaxAllocation || alignment > UINT16_MAX) {
            rejectLocked();
            return nullptr;
        }
        charge = chargedSize(size, alignment);
        if (charge > Budget - reservedOrdinaryBytes_) {
            rejectLocked();
            return nullptr;
        }
        for (auto& candidate : records_) {
            if (candidate.size == 0) {
                record = &candidate;
                break;
            }
        }
        if (!record) {
            rejectLocked();
            return nullptr;
        }
        record->size = static_cast<uint16_t>(size);
        record->alignment = static_cast<uint16_t>(alignment);
        reservedOrdinaryBytes_ += charge;
    }

    const size_t heapAlignment = effectiveAlignment(alignment);
    void* storage = nullptr;
#if defined(ESP_PLATFORM)
    constexpr size_t minimumFree = MATRIX_PAYLOAD_HEAP_MIN_FREE;
    const size_t before = heap_caps_get_free_size(HeapCaps);
    if (before >= minimumFree && charge <= before - minimumFree) {
        storage = allocateHeap(charge, heapAlignment);
        if (storage && heap_caps_get_free_size(HeapCaps) < minimumFree) {
            freeHeap(storage, heapAlignment);
            storage = nullptr;
        }
    }
#else
    storage = allocateHeap(charge, heapAlignment);
#endif

    const std::lock_guard<Mutex> lock(mutex_);
    if (!storage) {
        *record = Record{};
        reservedOrdinaryBytes_ -= charge;
        rejectLocked();
        return nullptr;
    }
    record->storage = storage;
    accountLocked(charge);
    return storage;
}

void ManagedHeapBackend::deallocateLifecycleLocked(void* storage, size_t size, size_t alignment) noexcept {
    void* blocks[] = {lifecycleSmall_, lifecycleLarge_};
    const size_t capacities[] = {sizeof(lifecycleSmall_), sizeof(lifecycleLarge_)};
    for (size_t i = 0; i < 2; ++i) {
        auto& record = lifecycle_[i];
        if (storage == blocks[i] && record.size != 0 &&
            size == record.size && alignment == record.alignment) {
            record = LifecycleRecord{};
            allocatedBytes_ -= capacities[i];
            return;
        }
    }
}

void ManagedHeapBackend::deallocate(void* storage, size_t size, size_t alignment,
                                    PayloadCapacity capacity) noexcept {
    if (!storage) {
        return;
    }
    Record* record = nullptr;
    {
        const std::lock_guard<Mutex> lock(mutex_);
        if (capacity == PayloadCapacity::Lifecycle) {
            deallocateLifecycleLocked(storage, size, alignment);
            return;
        }
        if (capacity != PayloadCapacity::Ordinary) {
            return;
        }
        for (auto& candidate : records_) {
            if (candidate.storage == storage && candidate.size == size && candidate.alignment == alignment) {
                // Exclude duplicate frees while keeping the budget charged.
                candidate.storage = nullptr;
                record = &candidate;
                break;
            }
        }
    }
    if (!record) {
        return;
    }
    freeHeap(storage, effectiveAlignment(alignment));
    const size_t charge = chargedSize(size, alignment);

    const std::lock_guard<Mutex> lock(mutex_);
    *record = Record{};
    allocatedBytes_ -= charge;
    reservedOrdinaryBytes_ -= charge;
}

PayloadAllocationBackend::Statistics ManagedHeapBackend::statistics() const noexcept {
#if defined(ESP_PLATFORM)
    constexpr size_t minimumFree = MATRIX_PAYLOAD_HEAP_MIN_FREE;
    const size_t free = heap_caps_get_free_size(HeapCaps);
    const size_t headroom = free > minimumFree ? free - minimumFree : 0;
    const size_t heapLimit = std::min(headroom, heap_caps_get_largest_free_block(HeapCaps));
#else
    const size_t heapLimit = Budget;
#endif

    const std::lock_guard<Mutex> lock(mutex_);
    size_t largest = 0;
    for (const auto& record : records_) {
        if (record.size == 0) {
            const size_t bytes = std::min(heapLimit, Budget - reservedOrdinaryBytes_);
            largest = std::min({MaxAllocation, bytes & ~(Alignment - 1)});
            break;
        }
    }
    if (lifecycle_[1].size == 0) {
        largest = std::max(largest, sizeof(lifecycleLarge_));
    } else if (lifecycle_[0].size == 0) {
        largest = std::max(largest, sizeof(lifecycleSmall_));
    }
    return {allocatedBytes_, peakAllocatedBytes_, largest, allocationAttempts_, allocationFailures_};
}
