#pragma once

#include "PayloadManager.h"

#if defined(ESP_PLATFORM)
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#endif

#ifndef MATRIX_FIXED_POOL_SMALL_SIZE
#define MATRIX_FIXED_POOL_SMALL_SIZE 96
#endif
#ifndef MATRIX_FIXED_POOL_SMALL_COUNT
#define MATRIX_FIXED_POOL_SMALL_COUNT 4
#endif
#ifndef MATRIX_FIXED_POOL_SMALL_LIFECYCLE_COUNT
#define MATRIX_FIXED_POOL_SMALL_LIFECYCLE_COUNT 1
#endif
#ifndef MATRIX_FIXED_POOL_MEDIUM_SIZE
#define MATRIX_FIXED_POOL_MEDIUM_SIZE 384
#endif
#ifndef MATRIX_FIXED_POOL_MEDIUM_COUNT
#define MATRIX_FIXED_POOL_MEDIUM_COUNT 2
#endif
#ifndef MATRIX_FIXED_POOL_MEDIUM_LIFECYCLE_COUNT
#define MATRIX_FIXED_POOL_MEDIUM_LIFECYCLE_COUNT 1
#endif
#ifndef MATRIX_FIXED_POOL_LARGE_SIZE
#define MATRIX_FIXED_POOL_LARGE_SIZE 3712
#endif
#ifndef MATRIX_FIXED_POOL_LARGE_COUNT
#define MATRIX_FIXED_POOL_LARGE_COUNT 1
#endif
#ifndef MATRIX_FIXED_POOL_LARGE_LIFECYCLE_COUNT
#define MATRIX_FIXED_POOL_LARGE_LIFECYCLE_COUNT 0
#endif

class FixedPoolBackend final : public PayloadAllocationBackend {
public:
    FixedPoolBackend() noexcept = default;
    FixedPoolBackend(const FixedPoolBackend&) = delete;
    FixedPoolBackend& operator=(const FixedPoolBackend&) = delete;

    void* allocate(size_t size, size_t alignment, PayloadCapacity capacity) noexcept override;
    void deallocate(void* storage, size_t size, size_t alignment,
                    PayloadCapacity capacity) noexcept override;

    // Byte counters charge whole occupied blocks. The largest free block
    // includes both capacity classes because the contract exposes one value.
    Statistics statistics() const noexcept override;

private:
    struct Pool {
        size_t size;
        size_t count;
        size_t lifecycleCount;
    };

    static constexpr size_t Alignment = 8;
    static constexpr Pool Pools[] = {
        {MATRIX_FIXED_POOL_SMALL_SIZE, MATRIX_FIXED_POOL_SMALL_COUNT,
         MATRIX_FIXED_POOL_SMALL_LIFECYCLE_COUNT},
        {MATRIX_FIXED_POOL_MEDIUM_SIZE, MATRIX_FIXED_POOL_MEDIUM_COUNT,
         MATRIX_FIXED_POOL_MEDIUM_LIFECYCLE_COUNT},
        {MATRIX_FIXED_POOL_LARGE_SIZE, MATRIX_FIXED_POOL_LARGE_COUNT,
         MATRIX_FIXED_POOL_LARGE_LIFECYCLE_COUNT}
    };
    static_assert(Pools[0].size > 0 && Pools[0].size < Pools[1].size &&
                  Pools[1].size < Pools[2].size, "Fixed pool sizes must be positive and increasing");
    static_assert(Pools[0].lifecycleCount <= Pools[0].count &&
                  Pools[1].lifecycleCount <= Pools[1].count &&
                  Pools[2].lifecycleCount <= Pools[2].count,
                  "Lifecycle blocks must fit within each pool");
    static_assert(Pools[0].lifecycleCount + Pools[1].lifecycleCount + Pools[2].lifecycleCount
                      >= PayloadManager::LifecycleCapacity,
                  "Fixed pools must provide at least two lifecycle blocks");

    static constexpr size_t BlockCount = Pools[0].count + Pools[1].count + Pools[2].count;
    static constexpr size_t StorageBytes =
        ((Pools[0].size + Alignment - 1) & ~(Alignment - 1)) * Pools[0].count +
        ((Pools[1].size + Alignment - 1) & ~(Alignment - 1)) * Pools[1].count +
        ((Pools[2].size + Alignment - 1) & ~(Alignment - 1)) * Pools[2].count;

    static size_t stride(const Pool& pool) noexcept {
        return (pool.size + Alignment - 1) & ~(Alignment - 1);
    }

#if defined(ESP_PLATFORM)
    // The ESP32 lock is initialized in place and prevents task preemption
    // while its bounded metadata scan is in progress.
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

    alignas(Alignment) unsigned char storage_[StorageBytes];
    bool occupied_[BlockCount]{};
    mutable Mutex mutex_;
    size_t allocatedBytes_ = 0;
    size_t peakAllocatedBytes_ = 0;
    uint32_t allocationAttempts_ = 0;
    uint32_t allocationFailures_ = 0;
};
