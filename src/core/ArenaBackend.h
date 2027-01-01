#pragma once

#include "PayloadManager.h"

#if defined(ESP_PLATFORM)
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>
#endif

#ifndef MATRIX_PAYLOAD_ARENA_CAPACITY
#define MATRIX_PAYLOAD_ARENA_CAPACITY 4864
#endif

#ifndef MATRIX_PAYLOAD_ARENA_LIFECYCLE_CAPACITY
#define MATRIX_PAYLOAD_ARENA_LIFECYCLE_CAPACITY 480
#endif

class ArenaBackend final : public PayloadAllocationBackend {
public:
    ArenaBackend() noexcept;
    ArenaBackend(const ArenaBackend&) = delete;
    ArenaBackend& operator=(const ArenaBackend&) = delete;

    void* allocate(size_t size, size_t alignment, PayloadCapacity capacity) noexcept override;
    void deallocate(void* storage, size_t size, size_t alignment,
                    PayloadCapacity capacity) noexcept override;

    // Current and peak bytes charge the requested sizes rounded up to eight.
    // Largest block is the largest contiguous free span in either region for
    // an eight-byte-aligned request. Stronger alignment can reduce what fits.
    Statistics statistics() const noexcept override;

private:
    static constexpr size_t Quantum = 8;
    static constexpr size_t Capacity = MATRIX_PAYLOAD_ARENA_CAPACITY;
    static constexpr size_t LifecycleCapacity = MATRIX_PAYLOAD_ARENA_LIFECYCLE_CAPACITY;
    static_assert(MATRIX_PAYLOAD_ARENA_CAPACITY > MATRIX_PAYLOAD_ARENA_LIFECYCLE_CAPACITY &&
                  MATRIX_PAYLOAD_ARENA_LIFECYCLE_CAPACITY > 0 &&
                  Capacity % Quantum == 0 && LifecycleCapacity % Quantum == 0,
                  "Arena regions must be nonempty multiples of eight bytes");
    static constexpr size_t QuantumCount = Capacity / Quantum;
    static constexpr size_t OrdinaryEnd = (Capacity - LifecycleCapacity) / Quantum;

    enum class Mark : uint8_t { Interior, FreeStart, UsedStart };
    struct Region {
        size_t begin;
        size_t end;
    };

    static Region region(PayloadCapacity capacity) noexcept;
    static bool validRequest(size_t size, size_t alignment, Region region) noexcept;
    Mark mark(size_t quantum) const noexcept;
    void setMark(size_t quantum, Mark value) noexcept;
    size_t blockEnd(size_t begin, size_t limit) const noexcept;
    size_t largestFree(Region region) const noexcept;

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

    alignas(Quantum) unsigned char storage_[Capacity];
    // Two bits per quantum, kept outside the payload storage.
    uint8_t marks_[(QuantumCount + 3) / 4]{};
    mutable Mutex mutex_;
    size_t allocatedBytes_ = 0;
    size_t peakAllocatedBytes_ = 0;
    uint32_t allocationAttempts_ = 0;
    uint32_t allocationFailures_ = 0;
};
