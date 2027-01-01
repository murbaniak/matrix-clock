#pragma once

#include "PayloadManager.h"

#if defined(ESP_PLATFORM)
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#endif

#ifndef MATRIX_PAYLOAD_HEAP_ORDINARY_BUDGET
#define MATRIX_PAYLOAD_HEAP_ORDINARY_BUDGET 4384
#endif

#ifndef MATRIX_PAYLOAD_HEAP_MAX_ALLOCATION
#define MATRIX_PAYLOAD_HEAP_MAX_ALLOCATION 4384
#endif

#ifndef MATRIX_PAYLOAD_HEAP_MIN_FREE
#define MATRIX_PAYLOAD_HEAP_MIN_FREE 8192
#endif

class ManagedHeapBackend final : public PayloadAllocationBackend {
public:
    ManagedHeapBackend() noexcept = default;
    ManagedHeapBackend(const ManagedHeapBackend&) = delete;
    ManagedHeapBackend& operator=(const ManagedHeapBackend&) = delete;

    // Return all allocations before destroying the backend.
    void* allocate(size_t size, size_t alignment, PayloadCapacity capacity) noexcept override;
    void deallocate(void* storage, size_t size, size_t alignment,
                    PayloadCapacity capacity) noexcept override;

    // Current and peak bytes charge ordinary requests rounded up to the
    // effective alignment and occupied lifecycle blocks at their full size.
    // In-flight allocations affect admission and largest-block estimates, but
    // enter current/peak bytes only when accepted. A releasing block remains
    // charged until free finishes. Platform allocator overhead is excluded.
    // Largest is the maximum of the available lifecycle block size and a
    // snapshot estimate for an eight-byte-aligned ordinary allocation.
    Statistics statistics() const noexcept override;

private:
    static constexpr size_t Alignment = 8;
    static constexpr size_t Budget = MATRIX_PAYLOAD_HEAP_ORDINARY_BUDGET;
    static constexpr size_t MaxAllocation = MATRIX_PAYLOAD_HEAP_MAX_ALLOCATION;
    static constexpr size_t RecordCount = PayloadManager::DescriptorCapacity - PayloadManager::LifecycleCapacity;
    static_assert(MATRIX_PAYLOAD_HEAP_ORDINARY_BUDGET > 0 &&
                  MATRIX_PAYLOAD_HEAP_MAX_ALLOCATION > 0 && MaxAllocation <= UINT16_MAX &&
                  MATRIX_PAYLOAD_HEAP_MIN_FREE >= 0,
                  "Managed heap requires a positive budget and a request limit that fits in 16 bits");

    struct Record {
        void* storage = nullptr;
        // Nonzero size with null storage means an allocation or free is in flight.
        uint16_t size = 0;
        uint16_t alignment = 0;
    };

    struct LifecycleRecord {
        uint16_t size = 0;
        uint8_t alignment = 0;
    };

#if defined(ESP_PLATFORM)
    class Mutex {
    public:
        void lock() noexcept { portENTER_CRITICAL(&mux_); }
        void unlock() noexcept { portEXIT_CRITICAL(&mux_); }

    private:
        portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
    };
#else
    using Mutex = std::mutex;
#endif

    static size_t effectiveAlignment(size_t alignment) noexcept;
    static size_t chargedSize(size_t size, size_t alignment) noexcept;
    void rejectLocked() noexcept;
    void accountLocked(size_t charge) noexcept;
    void* allocateLifecycleLocked(size_t size, size_t alignment) noexcept;
    void deallocateLifecycleLocked(void* storage, size_t size, size_t alignment) noexcept;

    alignas(Alignment) unsigned char lifecycleSmall_[96];
    alignas(Alignment) unsigned char lifecycleLarge_[384];
    LifecycleRecord lifecycle_[2]{};
    Record records_[RecordCount]{};
    mutable Mutex mutex_;
    size_t reservedOrdinaryBytes_ = 0;
    size_t allocatedBytes_ = 0;
    size_t peakAllocatedBytes_ = 0;
    uint32_t allocationAttempts_ = 0;
    uint32_t allocationFailures_ = 0;
};
