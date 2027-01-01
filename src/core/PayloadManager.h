#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <new>
#include <type_traits>
#include <utility>

#ifndef MATRIX_PAYLOAD_DESCRIPTOR_CAPACITY
#define MATRIX_PAYLOAD_DESCRIPTOR_CAPACITY 80
#endif

#ifndef MATRIX_PAYLOAD_SMALL_FAST_PATH
#define MATRIX_PAYLOAD_SMALL_FAST_PATH 1
#endif

#ifndef MATRIX_PAYLOAD_INLINE_CAPACITY
#define MATRIX_PAYLOAD_INLINE_CAPACITY 64
#endif

enum class PayloadCapacity : uint8_t { Ordinary, Lifecycle };

class PayloadAllocationBackend {
public:
    struct Statistics {
        size_t allocatedBytes;
        size_t peakAllocatedBytes;
        size_t largestAllocatableBlock;
        uint32_t allocationAttempts;
        uint32_t allocationFailures;
    };

    virtual ~PayloadAllocationBackend() = default;
    // Thread-safe operations. Null signals failure. Successful allocations are
    // exclusive and suitably aligned through deallocation. Lifecycle storage
    // must be secured in advance and unavailable to ordinary allocations.
    virtual void* allocate(size_t size, size_t alignment, PayloadCapacity capacity) noexcept = 0;
    virtual void deallocate(void* storage, size_t size, size_t alignment,
                            PayloadCapacity capacity) noexcept = 0;
    virtual Statistics statistics() const noexcept = 0;
};

class PayloadManager {
    struct Type;

public:
    static constexpr size_t DescriptorCapacity = MATRIX_PAYLOAD_DESCRIPTOR_CAPACITY;
    static constexpr size_t LifecycleCapacity = 2;
    static_assert(DescriptorCapacity > LifecycleCapacity && DescriptorCapacity <= 256,
                  "Payload descriptor indices must fit in eight bits");

    using Owner = uint8_t; // Nonzero identity assigned by the caller.

    // A stale handle can collide after the same slot cycles through all
    // nonzero 24-bit generations.
    class Handle {
    public:
        constexpr Handle() noexcept = default;
        explicit constexpr operator bool() const noexcept { return value_ != 0; }
        constexpr bool operator==(Handle other) const noexcept { return value_ == other.value_; }
        constexpr bool operator!=(Handle other) const noexcept { return !(*this == other); }

    private:
        friend class PayloadManager;
        explicit constexpr Handle(uint32_t value) noexcept : value_(value) {}
        uint32_t value_ = 0;
    };

    enum class Result : uint8_t {
        Ok, InvalidHandle, InvalidOwner, InvalidState, WrongType,
        DescriptorsExhausted, AllocationFailed, ConstructionFailed,
        ReaderLimit, Count
    };

    struct Diagnostics {
        struct StorageUsage {
            uint32_t allocations = 0; // Successful reservations, saturating.
            uint16_t inUse = 0;        // Includes retired and reclaiming payloads.
            uint16_t peakInUse = 0;
        };

        uint16_t inUse = 0;
        uint16_t peakInUse = 0;
        uint16_t lifecycleInUse = 0;
        uint16_t peakLifecycleInUse = 0;
        uint32_t generationWraps = 0;
        std::array<uint32_t, static_cast<size_t>(Result::Count)> rejections{};
        StorageUsage inlineStorage;
        StorageUsage backendStorage;
    };

    class UntypedReadLease {
    public:
        UntypedReadLease() noexcept = default;
        ~UntypedReadLease() noexcept;
        UntypedReadLease(const UntypedReadLease&) = delete;
        UntypedReadLease& operator=(const UntypedReadLease&) = delete;
        UntypedReadLease(UntypedReadLease&& other) noexcept;
        UntypedReadLease& operator=(UntypedReadLease&& other) noexcept;

        explicit operator bool() const noexcept { return payload_ != nullptr; }
        void reset() noexcept;

        template<class T>
        const T* get() const noexcept {
            return payload_ && type_ == &PayloadManager::type<T>()
                ? static_cast<const T*>(payload_) : nullptr;
        }

    private:
        friend class PayloadManager;
        void take(UntypedReadLease& other) noexcept;
        void clear() noexcept;

        PayloadManager* manager_ = nullptr;
        Handle handle_;
        const void* payload_ = nullptr;
        const Type* type_ = nullptr;
    };

    template<class T>
    class ReadLease {
    public:
        ReadLease() noexcept = default;
        ~ReadLease() noexcept = default;
        ReadLease(const ReadLease&) = delete;
        ReadLease& operator=(const ReadLease&) = delete;
        ReadLease(ReadLease&&) noexcept = default;
        ReadLease& operator=(ReadLease&&) noexcept = default;

        explicit operator bool() const noexcept { return static_cast<bool>(lease_); }
        const T* get() const noexcept { return lease_.template get<T>(); }
        const T& operator*() const noexcept { return *get(); }
        const T* operator->() const noexcept { return get(); }
        void reset() noexcept { lease_.reset(); }

    private:
        friend class PayloadManager;
        UntypedReadLease lease_;
    };

    // Backend outlives the manager. Release all owners, reservations and leases
    // before destroying the manager. Handles are local to this manager.
    explicit PayloadManager(PayloadAllocationBackend& backend) noexcept : backend_(backend) {}
    PayloadManager(const PayloadManager&) = delete;
    PayloadManager& operator=(const PayloadManager&) = delete;

    template<class T>
    Result reserve(Owner owner, PayloadCapacity capacity, bool sensitive, Handle& handle) noexcept {
        return reserveStorage(owner, capacity, sensitive, type<T>(), handle);
    }

    // Construction and publication are separate. A failed constructor rolls
    // back the reservation. Without exceptions, construction must be noexcept.
    template<class T, class... Args>
    Result construct(Handle handle, Owner owner, Args&&... args) noexcept {
        void* storage = nullptr;
        const Result result = beginConstruction(handle, owner, type<T>(), storage);
        if (result != Result::Ok) {
            return result;
        }
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS) || defined(_CPPUNWIND)
        try {
            ::new (storage) T(std::forward<Args>(args)...);
        } catch (...) {
            return finishConstruction(handle, false);
        }
#else
        static_assert(std::is_nothrow_constructible<T, Args...>::value,
                      "Payload construction must be noexcept when exceptions are disabled");
        ::new (storage) T(std::forward<Args>(args)...);
#endif
        return finishConstruction(handle, true);
    }

    Result publish(Handle handle, Owner owner) noexcept;
    Result rollback(Handle handle, Owner owner) noexcept;
    Result transfer(Handle handle, Owner currentOwner, Owner nextOwner) noexcept;
    Result release(Handle handle, Owner owner) noexcept;

    // Only published objects are readable. Supply an empty lease.
    Result read(Handle handle, UntypedReadLease& lease) noexcept;

    template<class T>
    Result read(Handle handle, ReadLease<T>& lease) noexcept {
        return beginRead(handle, &type<T>(), lease.lease_);
    }

    Diagnostics diagnostics() const noexcept;

private:
    struct Type {
        size_t size;
        size_t alignment;
        void (*destroy)(void*);
    };

    template<class T>
    static const Type& type() noexcept {
        static_assert(std::is_object<T>::value && !std::is_array<T>::value &&
                      !std::is_const<T>::value && !std::is_volatile<T>::value &&
                      std::is_nothrow_destructible<T>::value,
                      "Payloads must be unqualified non-array objects with noexcept destructors");
        static const Type value{sizeof(T), alignof(T), [](void* storage) {
            static_cast<T*>(storage)->~T();
        }};
        return value;
    }

    enum class State : uint8_t {
        Free, Allocating, Reserved, Constructing, Constructed, Owned, Retired, Reclaiming
    };

    struct Descriptor {
        void* storage = nullptr;
        const Type* type = nullptr;
        uint32_t generation = 0;
        Owner owner = 0;
        uint8_t readers = 0;
        State state = State::Free;
        bool sensitive = false;
    };

#if defined(ESP_PLATFORM) || defined(ARDUINO_ARCH_ESP32)
    static_assert(sizeof(Handle) == 4, "ESP32 payload handles must be 4 bytes");
    static_assert(sizeof(Descriptor) == 16, "ESP32 payload descriptors must be 16 bytes");
#endif

    static constexpr size_t InlineAlignment = 8;
#if MATRIX_PAYLOAD_SMALL_FAST_PATH
    static_assert(MATRIX_PAYLOAD_INLINE_CAPACITY > 0, "Enabled inline storage needs a positive capacity");
    struct alignas(InlineAlignment) InlineBuffer {
        unsigned char bytes[MATRIX_PAYLOAD_INLINE_CAPACITY];
    };
#endif

    static constexpr uint32_t MaxGeneration = 0xFFFFFF;
    static constexpr size_t index(Handle handle) noexcept { return handle.value_ & 0xFF; }
    static PayloadCapacity capacityOf(size_t slot) noexcept;

    Descriptor* findLocked(Handle handle) noexcept;
    Result checkOwnerLocked(Handle handle, Owner owner, Descriptor*& descriptor) noexcept;
    Result rejectLocked(Result reason) noexcept;
    Result reject(Result reason) noexcept;
    Result reserveStorage(Owner owner, PayloadCapacity capacity, bool sensitive,
                          const Type& type, Handle& handle) noexcept;
    Result beginConstruction(Handle handle, Owner owner, const Type& type, void*& storage) noexcept;
    Result finishConstruction(Handle handle, bool constructed) noexcept;
    Result beginRead(Handle handle, const Type* expectedType, UntypedReadLease& lease) noexcept;
    void endRead(Handle handle) noexcept;
    void reclaim(size_t slot, bool constructed) noexcept;
    void freeLocked(size_t slot) noexcept;
    void* inlineAddress(size_t slot) noexcept;

    PayloadAllocationBackend& backend_;
    mutable std::mutex mutex_;
    std::array<Descriptor, DescriptorCapacity> descriptors_{};
#if MATRIX_PAYLOAD_SMALL_FAST_PATH
    std::array<InlineBuffer, DescriptorCapacity> inlineBuffers_;
#endif
    Diagnostics diagnostics_;
    size_t nextOrdinary_ = 0;
    size_t nextLifecycle_ = 0;
};

static_assert(sizeof(PayloadManager::Handle) == sizeof(uint32_t), "Payload handles must be 32 bit");
