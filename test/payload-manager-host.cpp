#include "src/core/PayloadManager.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <exception>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using Manager = PayloadManager;
using Result = Manager::Result;
using Handle = Manager::Handle;
using Capacity = PayloadCapacity;
constexpr Manager::Owner Owner = 1;
constexpr bool InlineEnabled = MATRIX_PAYLOAD_SMALL_FAST_PATH != 0;

#define CHECK(condition) do { if (!(condition)) { \
    throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #condition); \
} } while (false)

class TestBackend final : public PayloadAllocationBackend {
public:
    bool failNext = false;
    bool inspectZeroes = false;
    bool zeroed = false;
    bool invalidFree = false;

    void* allocate(size_t size, size_t alignment, Capacity capacity) noexcept override {
        const std::lock_guard<std::mutex> lock(mutex_);
        ++stats_.allocationAttempts;
        const bool fail = std::exchange(failNext, false);
        const size_t ordinary = slots_.size() - Manager::LifecycleCapacity;
        const bool lifecycle = capacity == Capacity::Lifecycle;
        if (!fail && size <= BlockSize && alignment <= Alignment) {
            for (size_t i = lifecycle ? ordinary : 0; i < (lifecycle ? slots_.size() : ordinary); ++i) {
                auto& slot = slots_[i];
                if (!slot.size) {
                    slot.size = size;
                    slot.alignment = alignment;
                    if (inspectZeroes) {
                        std::memset(slot.bytes, 0xA5, size);
                    }
                    stats_.allocatedBytes += size;
                    stats_.peakAllocatedBytes = std::max(stats_.peakAllocatedBytes, stats_.allocatedBytes);
                    return slot.bytes;
                }
            }
        }
        ++stats_.allocationFailures;
        return nullptr;
    }

    void deallocate(void* storage, size_t size, size_t alignment, Capacity capacity) noexcept override {
        const std::lock_guard<std::mutex> lock(mutex_);
        const size_t ordinary = slots_.size() - Manager::LifecycleCapacity;
        const bool lifecycle = capacity == Capacity::Lifecycle;
        for (size_t i = lifecycle ? ordinary : 0; i < (lifecycle ? slots_.size() : ordinary); ++i) {
            auto& slot = slots_[i];
            if (slot.bytes == storage && slot.size == size && slot.alignment == alignment) {
                if (inspectZeroes) {
                    zeroed = std::all_of(slot.bytes, slot.bytes + size,
                                         [](unsigned char byte) { return byte == 0; });
                }
                slot.size = 0;
                stats_.allocatedBytes -= size;
                return;
            }
        }
        invalidFree = true;
    }

    Statistics statistics() const noexcept override {
        const std::lock_guard<std::mutex> lock(mutex_);
        auto stats = stats_;
        for (const auto& slot : slots_) {
            if (!slot.size) {
                stats.largestAllocatableBlock = BlockSize;
                break;
            }
        }
        return stats;
    }

private:
    static constexpr size_t Alignment = 32;
    static constexpr size_t BlockSize = MATRIX_PAYLOAD_INLINE_CAPACITY + Alignment;
    struct Slot {
        alignas(Alignment) unsigned char bytes[BlockSize];
        size_t size = 0;
        size_t alignment = 0;
    };
    std::array<Slot, Manager::DescriptorCapacity> slots_;
    mutable std::mutex mutex_;
    Statistics stats_{};
};

struct Fixture {
    TestBackend backend;
    Manager manager{backend};

    template<class T>
    Handle reserve(Capacity capacity = Capacity::Ordinary, bool sensitive = false) {
        Handle handle;
        CHECK(manager.reserve<T>(Owner, capacity, sensitive, handle) == Result::Ok);
        return handle;
    }

    template<class T, class... Args>
    Handle publish(Args&&... args) {
        const auto handle = reserve<T>();
        CHECK(manager.construct<T>(handle, Owner, std::forward<Args>(args)...) == Result::Ok);
        CHECK(manager.publish(handle, Owner) == Result::Ok);
        return handle;
    }

    void recovered() const {
        const auto stats = manager.diagnostics();
        CHECK(stats.inUse == 0 && stats.lifecycleInUse == 0);
        CHECK(stats.inlineStorage.inUse == 0 && stats.backendStorage.inUse == 0);
        CHECK(backend.statistics().allocatedBytes == 0 && !backend.invalidFree);
    }
};

struct ExactSize { unsigned char bytes[MATRIX_PAYLOAD_INLINE_CAPACITY]; };
struct Oversize { unsigned char bytes[MATRIX_PAYLOAD_INLINE_CAPACITY + 1]; };
struct alignas(8) ExactAlignment { unsigned char value; };
struct alignas(16) Overaligned { unsigned char value; };
struct Tracked {
    explicit Tracked(unsigned& destroyed) noexcept : destroyed(destroyed) {}
    ~Tracked() { ++destroyed; }
    unsigned& destroyed;
};
struct Throwing {
    Throwing() { throw std::runtime_error("injected constructor failure"); }
};

void typed(Fixture& f) {
    const auto handle = f.publish<int>(42);
    Manager::ReadLease<int> lease;
    CHECK(f.manager.read(handle, lease) == Result::Ok && *lease == 42);
    lease.reset();
    CHECK(f.manager.release(handle, Owner) == Result::Ok);
}

template<class T>
void checkPlacement(Fixture& f, bool expectInline) {
    const auto attempts = f.backend.statistics().allocationAttempts;
    const auto before = f.manager.diagnostics();
    const auto handle = f.publish<T>();
    const auto after = f.manager.diagnostics();
    CHECK(after.inlineStorage.inUse == before.inlineStorage.inUse + expectInline);
    CHECK(after.backendStorage.inUse == before.backendStorage.inUse + !expectInline);
    CHECK(after.inlineStorage.allocations == before.inlineStorage.allocations + expectInline);
    CHECK(after.backendStorage.allocations == before.backendStorage.allocations + !expectInline);
    CHECK(f.backend.statistics().allocationAttempts == attempts + !expectInline);
    Manager::ReadLease<T> lease;
    CHECK(f.manager.read(handle, lease) == Result::Ok);
    CHECK(reinterpret_cast<uintptr_t>(lease.get()) % alignof(T) == 0);
    lease.reset();
    CHECK(f.manager.release(handle, Owner) == Result::Ok);
}

void boundaries(Fixture& f) {
    checkPlacement<ExactSize>(f, InlineEnabled);
    checkPlacement<ExactAlignment>(f, InlineEnabled && sizeof(ExactAlignment) <= sizeof(ExactSize));
    checkPlacement<Oversize>(f, false);
    checkPlacement<Overaligned>(f, false);
}

void fallback(Fixture& f) {
    const auto small = f.reserve<int>();
    const auto large = f.reserve<Oversize>();
    const auto stats = f.manager.diagnostics();
    const unsigned inlineCount = InlineEnabled && sizeof(int) <= sizeof(ExactSize) ? 1 : 0;
    CHECK(stats.inlineStorage.peakInUse == inlineCount);
    CHECK(stats.backendStorage.peakInUse == 2 - inlineCount);
    CHECK(f.manager.rollback(large, Owner) == Result::Ok);
    CHECK(f.manager.rollback(small, Owner) == Result::Ok);
}

void saturation(Fixture& f) {
    std::vector<Handle> handles;
    for (size_t i = 0; i < Manager::DescriptorCapacity - Manager::LifecycleCapacity; ++i) {
        handles.push_back(f.reserve<int>());
    }
    Handle extra;
    CHECK(f.manager.reserve<int>(Owner, Capacity::Ordinary, false, extra) == Result::DescriptorsExhausted);
    CHECK(!extra);
    for (const auto handle : handles) {
        CHECK(f.manager.rollback(handle, Owner) == Result::Ok);
    }
    CHECK(f.manager.rollback(f.reserve<int>(), Owner) == Result::Ok);
}

void stale(Fixture& f) {
    CHECK(f.manager.release({}, Owner) == Result::InvalidHandle);
    const auto old = f.reserve<int>();
    CHECK(f.manager.rollback(old, Owner) == Result::Ok);
    for (size_t i = 0; i < Manager::DescriptorCapacity - Manager::LifecycleCapacity; ++i) {
        const auto current = f.reserve<int>();
        CHECK(current != old);
        CHECK(f.manager.rollback(old, Owner) == Result::InvalidHandle);
        CHECK(f.manager.rollback(current, Owner) == Result::Ok);
    }
}

void ownership(Fixture& f) {
    Handle handle;
    CHECK(f.manager.reserve<int>(0, Capacity::Ordinary, false, handle) == Result::InvalidOwner);
    handle = f.reserve<int>();
    CHECK(f.manager.transfer(handle, Owner, 0) == Result::InvalidOwner);
    CHECK(f.manager.transfer(handle, Owner, 2) == Result::Ok);
    CHECK(f.manager.rollback(handle, Owner) == Result::InvalidOwner);
    CHECK(f.manager.construct<int>(handle, 2, 12) == Result::Ok);
    CHECK(f.manager.publish(handle, 2) == Result::Ok);
    CHECK(f.manager.transfer(handle, 2, Owner) == Result::Ok);
    CHECK(f.manager.release(handle, 2) == Result::InvalidOwner);
    CHECK(f.manager.release(handle, Owner) == Result::Ok);
}

void invalidTransitions(Fixture& f) {
    const auto handle = f.reserve<int>();
    Manager::ReadLease<int> lease;
    Manager::ReadLease<long> wrongLease;
    CHECK(f.manager.read(handle, lease) == Result::InvalidState);
    CHECK(f.manager.publish(handle, Owner) == Result::InvalidState);
    CHECK(f.manager.release(handle, Owner) == Result::InvalidState);
    CHECK(f.manager.construct<long>(handle, Owner, 0L) == Result::WrongType);
    CHECK(f.manager.construct<int>(handle, Owner, 3) == Result::Ok);
    CHECK(f.manager.construct<int>(handle, Owner, 4) == Result::InvalidState);
    CHECK(f.manager.publish(handle, Owner) == Result::Ok);
    CHECK(f.manager.publish(handle, Owner) == Result::InvalidState);
    CHECK(f.manager.rollback(handle, Owner) == Result::InvalidState);
    CHECK(f.manager.read(handle, wrongLease) == Result::WrongType);
    CHECK(f.manager.release(handle, Owner) == Result::Ok);
}

void rollback(Fixture& f) {
    CHECK(f.manager.rollback(f.reserve<int>(), Owner) == Result::Ok);
    const auto throwing = f.reserve<Throwing>();
    CHECK(f.manager.construct<Throwing>(throwing, Owner) == Result::ConstructionFailed);
    CHECK(f.manager.rollback(throwing, Owner) == Result::InvalidHandle);
    unsigned destroyed = 0;
    const auto constructed = f.reserve<Tracked>();
    CHECK(f.manager.construct<Tracked>(constructed, Owner, destroyed) == Result::Ok);
    CHECK(f.manager.rollback(constructed, Owner) == Result::Ok && destroyed == 1);
}

void leaseMoves(Fixture& f) {
    const auto handle = f.publish<int>(7);
    Manager::ReadLease<int> first, second;
    CHECK(f.manager.read(handle, first) == Result::Ok);
    CHECK(f.manager.read(handle, second) == Result::Ok);
    CHECK(f.manager.read(handle, second) == Result::InvalidState);
    Manager::ReadLease<int> moved(std::move(first));
    CHECK(!first && *moved == 7);
    second = std::move(moved);
    CHECK(!moved && *second == 7);
    CHECK(f.manager.release(handle, Owner) == Result::Ok);
    CHECK(f.manager.diagnostics().inUse == 1);
    second.reset();
}

void deferred(Fixture& f) {
    const auto handle = f.publish<Oversize>();
    Manager::ReadLease<Oversize> lease, late;
    CHECK(f.manager.read(handle, lease) == Result::Ok);
    CHECK(f.manager.release(handle, Owner) == Result::Ok);
    CHECK(f.manager.read(handle, late) == Result::InvalidState);
    CHECK(f.backend.statistics().allocatedBytes == sizeof(Oversize));
    lease.reset();
    CHECK(f.backend.statistics().allocatedBytes == 0);
}

void destruction(Fixture& f) {
    unsigned destroyed = 0;
    const auto handle = f.publish<Tracked>(destroyed);
    Manager::ReadLease<Tracked> first, last;
    CHECK(f.manager.read(handle, first) == Result::Ok);
    CHECK(f.manager.read(handle, last) == Result::Ok);
    CHECK(f.manager.release(handle, Owner) == Result::Ok && destroyed == 0);
    first.reset();
    CHECK(destroyed == 0);
    last.reset();
    CHECK(destroyed == 1);
    CHECK(f.manager.release(handle, Owner) == Result::InvalidHandle && destroyed == 1);
}

void zeroization(Fixture& f) {
    f.backend.inspectZeroes = true;
    CHECK(f.manager.rollback(f.reserve<Oversize>(Capacity::Ordinary, true), Owner) == Result::Ok);
    CHECK(f.backend.zeroed);
    f.backend.zeroed = false;
    Oversize secret;
    std::memset(&secret, 0xAC, sizeof(secret));
    auto handle = f.reserve<Oversize>(Capacity::Ordinary, true);
    CHECK(f.manager.construct<Oversize>(handle, Owner, secret) == Result::Ok);
    CHECK(f.manager.publish(handle, Owner) == Result::Ok);
    CHECK(f.manager.release(handle, Owner) == Result::Ok && f.backend.zeroed);
}

void readerLimit(Fixture& f) {
    const auto handle = f.publish<int>(8);
    std::array<Manager::ReadLease<int>, 255> leases;
    Manager::ReadLease<int> extra;
    for (auto& lease : leases) {
        CHECK(f.manager.read(handle, lease) == Result::Ok);
    }
    CHECK(f.manager.read(handle, extra) == Result::ReaderLimit && !extra);
    leases.front().reset();
    CHECK(f.manager.read(handle, extra) == Result::Ok);
    CHECK(f.manager.release(handle, Owner) == Result::Ok);
}

void allocationFailure(Fixture& f) {
    Handle handle;
    f.backend.failNext = true;
    CHECK(f.manager.reserve<Oversize>(Owner, Capacity::Ordinary, false, handle) == Result::AllocationFailed);
    CHECK(!handle && f.backend.statistics().allocationFailures == 1);
    f.recovered();
    CHECK(f.manager.rollback(f.reserve<Oversize>(), Owner) == Result::Ok);
}

void lifecycle(Fixture& f) {
    std::vector<Handle> ordinary;
    for (size_t i = 0; i < Manager::DescriptorCapacity - Manager::LifecycleCapacity; ++i) {
        ordinary.push_back(f.reserve<Oversize>());
    }
    const auto small = f.reserve<int>(Capacity::Lifecycle);
    const auto large = f.reserve<Oversize>(Capacity::Lifecycle);
    Handle excess;
    CHECK(f.manager.reserve<int>(Owner, Capacity::Lifecycle, false, excess) == Result::DescriptorsExhausted);
    CHECK(f.manager.diagnostics().peakLifecycleInUse == 2);
    CHECK(f.manager.transfer(small, Owner, 2) == Result::Ok);
    CHECK(f.manager.rollback(small, 2) == Result::Ok);
    CHECK(f.manager.rollback(large, Owner) == Result::Ok);
    for (const auto handle : ordinary) {
        CHECK(f.manager.rollback(handle, Owner) == Result::Ok);
    }
}

void concurrent(Fixture& f) {
    std::atomic<unsigned> ready{0};
    std::atomic<bool> start{false};
    std::array<std::exception_ptr, 4> failures{};
    std::array<std::thread, 4> workers;
    for (size_t i = 0; i < workers.size(); ++i) {
        workers[i] = std::thread([&, i] {
            ++ready;
            while (!start) {
                std::this_thread::yield();
            }
            try {
                for (unsigned step = 0; step < 300; ++step) {
                    const auto handle = f.publish<int>(static_cast<int>(i * 300 + step));
                    Manager::ReadLease<int> lease;
                    CHECK(f.manager.read(handle, lease) == Result::Ok);
                    CHECK(f.manager.release(handle, Owner) == Result::Ok);
                    CHECK(*lease == static_cast<int>(i * 300 + step));
                    const auto large = f.publish<Oversize>();
                    Manager::ReadLease<Oversize> backendLease;
                    CHECK(f.manager.read(large, backendLease) == Result::Ok);
                    CHECK(f.manager.release(large, Owner) == Result::Ok);
                }
            } catch (...) {
                failures[i] = std::current_exception();
            }
        });
    }
    while (ready != workers.size()) {
        std::this_thread::yield();
    }
    start = true;
    for (auto& worker : workers) {
        worker.join();
    }
    for (const auto& failure : failures) {
        if (failure) {
            std::rethrow_exception(failure);
        }
    }
    unsigned destroyed = 0;
    const auto handle = f.publish<Tracked>(destroyed);
    Manager::ReadLease<Tracked> lease;
    CHECK(f.manager.read(handle, lease) == Result::Ok);
    CHECK(f.manager.release(handle, Owner) == Result::Ok && destroyed == 0);
    std::thread consumer([lease = std::move(lease)]() mutable { lease.reset(); });
    consumer.join();
    CHECK(destroyed == 1);
}

void randomized(Fixture& f) {
    struct Entry {
        Handle handle;
        int value;
        bool retired = false;
        Manager::ReadLease<int> lease;
    };
    std::mt19937 rng(0x504D1701);
    std::vector<Entry> live;
    for (int step = 0; step < 2500; ++step) {
        if (live.empty() || (rng() % 2 == 0 && live.size() < Manager::DescriptorCapacity - 2)) {
            live.push_back({f.publish<int>(step), step, false, {}});
            continue;
        }
        const auto index = rng() % live.size();
        auto& entry = live[index];
        if (!entry.retired && !entry.lease && rng() % 2 == 0) {
            CHECK(f.manager.read(entry.handle, entry.lease) == Result::Ok);
            continue;
        }
        if (!entry.retired) {
            CHECK(f.manager.release(entry.handle, Owner) == Result::Ok);
            entry.retired = true;
            if (entry.lease && rng() % 2 == 0) {
                continue;
            }
        }
        if (entry.lease) {
            CHECK(*entry.lease == entry.value);
        }
        live.erase(live.begin() + index);
    }
    for (auto& entry : live) {
        if (!entry.retired) {
            CHECK(f.manager.release(entry.handle, Owner) == Result::Ok);
        }
    }
}

void generationWrap(Fixture& f) {
    // Holding one lifecycle slot pins every subsequent reservation to the other.
    const auto pinned = f.reserve<int>(Capacity::Lifecycle);
    const auto first = f.reserve<Oversize>(Capacity::Lifecycle);
    CHECK(f.manager.rollback(first, Owner) == Result::Ok);
    for (uint32_t generation = 2; generation <= 0xFFFFFF; ++generation) {
        const auto handle = f.reserve<Oversize>(Capacity::Lifecycle);
        CHECK(handle != first);
        CHECK(f.manager.rollback(handle, Owner) == Result::Ok);
    }
    Handle failed;
    f.backend.failNext = true;
    CHECK(f.manager.reserve<Oversize>(Owner, Capacity::Lifecycle, false, failed) == Result::AllocationFailed);
    CHECK(!failed && f.manager.diagnostics().generationWraps == 0);
    const auto wrapped = f.reserve<Oversize>(Capacity::Lifecycle);
    CHECK(wrapped == first && f.manager.diagnostics().generationWraps == 1);
    CHECK(f.manager.rollback(wrapped, Owner) == Result::Ok);
    CHECK(f.manager.rollback(pinned, Owner) == Result::Ok);
}
void untypedAcquisition(Fixture& f) {
    const auto handle = f.publish<int>(42);
    Manager::UntypedReadLease lease;
    CHECK(f.manager.read(handle, lease) == Result::Ok && lease);
    const auto* value = lease.get<int>();
    CHECK(value && *value == 42 && lease.get<int>() == value);
    lease.reset();
    CHECK(!lease && f.manager.release(handle, Owner) == Result::Ok);
}

void untypedWrongType(Fixture& f) {
    Manager::UntypedReadLease lease;
    const auto empty = f.manager.diagnostics();
    CHECK(!lease && !lease.get<int>() && !lease.get<long>());
    CHECK(f.manager.diagnostics().rejections == empty.rejections);

    unsigned destroyed = 0;
    const auto handle = f.publish<Tracked>(destroyed);
    CHECK(f.manager.read(handle, lease) == Result::Ok);
    const auto before = f.manager.diagnostics();
    for (unsigned i = 0; i < 300; ++i) {
        CHECK(!lease.get<int>() && !lease.get<long>());
    }
    const auto after = f.manager.diagnostics();
    CHECK(after.rejections == before.rejections && after.generationWraps == before.generationWraps);
    CHECK(after.inUse == before.inUse && after.peakInUse == before.peakInUse);
    CHECK(after.lifecycleInUse == before.lifecycleInUse && after.peakLifecycleInUse == before.peakLifecycleInUse);
    CHECK(after.inlineStorage.allocations == before.inlineStorage.allocations &&
          after.inlineStorage.inUse == before.inlineStorage.inUse &&
          after.inlineStorage.peakInUse == before.inlineStorage.peakInUse);
    CHECK(after.backendStorage.allocations == before.backendStorage.allocations &&
          after.backendStorage.inUse == before.backendStorage.inUse &&
          after.backendStorage.peakInUse == before.backendStorage.peakInUse);
    CHECK(lease.get<Tracked>() && f.manager.release(handle, Owner) == Result::Ok);
    CHECK(destroyed == 0);
    lease.reset();
    CHECK(destroyed == 1);
}

void untypedInvalidHandles(Fixture& f) {
    Manager::UntypedReadLease lease;
    CHECK(f.manager.read({}, lease) == Result::InvalidHandle && !lease);
    const auto handle = f.reserve<int>();
    CHECK(f.manager.read(handle, lease) == Result::InvalidState && !lease);
    CHECK(f.manager.construct<int>(handle, Owner, 17) == Result::Ok);
    CHECK(f.manager.read(handle, lease) == Result::InvalidState && !lease);
    CHECK(f.manager.rollback(handle, Owner) == Result::Ok);
    CHECK(f.manager.read(handle, lease) == Result::InvalidHandle && !lease);
}

void untypedNonempty(Fixture& f) {
    const auto first = f.publish<int>(19);
    const auto second = f.publish<long>(21L);
    Manager::UntypedReadLease lease;
    CHECK(f.manager.read(first, lease) == Result::Ok);
    const auto before = f.manager.diagnostics();
    CHECK(f.manager.read(second, lease) == Result::InvalidState);
    CHECK(f.manager.read({}, lease) == Result::InvalidState);
    const auto after = f.manager.diagnostics();
    const auto invalidState = static_cast<size_t>(Result::InvalidState);
    const auto invalidHandle = static_cast<size_t>(Result::InvalidHandle);
    CHECK(after.rejections[invalidState] == before.rejections[invalidState] + 2);
    CHECK(after.rejections[invalidHandle] == before.rejections[invalidHandle]);
    CHECK(lease.get<int>() && *lease.get<int>() == 19 && !lease.get<long>());
    CHECK(f.manager.release(second, Owner) == Result::Ok && f.manager.diagnostics().inUse == 1);
    CHECK(f.manager.release(first, Owner) == Result::Ok);
    lease.reset();
}

void untypedMoves(Fixture& f) {
    unsigned firstDestroyed = 0;
    unsigned secondDestroyed = 0;
    const auto first = f.publish<Tracked>(firstDestroyed);
    const auto second = f.publish<Tracked>(secondDestroyed);
    Manager::UntypedReadLease source, destination;
    CHECK(f.manager.read(first, source) == Result::Ok);
    CHECK(f.manager.read(second, destination) == Result::Ok);
    CHECK(f.manager.release(first, Owner) == Result::Ok);
    CHECK(f.manager.release(second, Owner) == Result::Ok);
    const auto* value = source.get<Tracked>();
    CHECK(value && firstDestroyed == 0 && secondDestroyed == 0);

    Manager::UntypedReadLease moved(std::move(source));
    CHECK(!source && !source.get<Tracked>() && moved.get<Tracked>() == value);
    source.reset();
    destination = std::move(moved);
    CHECK(!moved && destination.get<Tracked>() == value);
    CHECK(firstDestroyed == 0 && secondDestroyed == 1);
    auto& same = destination;
    destination = std::move(same);
    CHECK(destination.get<Tracked>() == value && firstDestroyed == 0);
    destination.reset();
    destination.reset();
    CHECK(!destination && firstDestroyed == 1 && secondDestroyed == 1);
}

void mixedReaders(Fixture& f) {
    unsigned destroyed = 0;
    const auto handle = f.publish<Tracked>(destroyed);
    Manager::ReadLease<Tracked> typedLease;
    Manager::UntypedReadLease late;
    CHECK(f.manager.read(handle, typedLease) == Result::Ok);
    {
        Manager::UntypedReadLease untyped;
        CHECK(f.manager.read(handle, untyped) == Result::Ok);
        CHECK(typedLease.get() && typedLease.get() == untyped.get<Tracked>());
        CHECK(f.manager.release(handle, Owner) == Result::Ok && destroyed == 0);
        CHECK(f.manager.read(handle, late) == Result::InvalidState && !late);
        typedLease.reset();
        CHECK(destroyed == 0 && untyped.get<Tracked>() && f.manager.diagnostics().inUse == 1);
    }
    CHECK(destroyed == 1 && f.manager.diagnostics().inUse == 0);
}

void mixedReaderLimit(Fixture& f) {
    const auto handle = f.publish<int>(31);
    std::array<Manager::ReadLease<int>, 127> typedLeases;
    std::array<Manager::UntypedReadLease, 128> untypedLeases;
    Manager::ReadLease<int> typedExtra;
    Manager::ReadLease<long> wrong;
    Manager::UntypedReadLease untypedExtra;
    for (auto& lease : typedLeases) {
        CHECK(f.manager.read(handle, lease) == Result::Ok);
    }
    for (auto& lease : untypedLeases) {
        CHECK(f.manager.read(handle, lease) == Result::Ok && !lease.get<long>());
    }
    CHECK(f.manager.read(handle, wrong) == Result::WrongType && !wrong);
    CHECK(f.manager.read(handle, typedExtra) == Result::ReaderLimit && !typedExtra);
    CHECK(f.manager.read(handle, untypedExtra) == Result::ReaderLimit && !untypedExtra);
    typedLeases.front().reset();
    CHECK(f.manager.read(handle, untypedExtra) == Result::Ok);
    untypedLeases.front().reset();
    CHECK(f.manager.read(handle, typedExtra) == Result::Ok && *typedExtra == 31);
    CHECK(f.manager.release(handle, Owner) == Result::Ok && f.manager.diagnostics().inUse == 1);
}

void untypedSensitiveReclamation(Fixture& f) {
    struct Sensitive {
        explicit Sensitive(unsigned& destroyed) noexcept : destroyed(destroyed) {
            std::memset(bytes, 0xA6, sizeof(bytes));
        }
        ~Sensitive() {
            ++destroyed;
        }
        unsigned& destroyed;
        unsigned char bytes[MATRIX_PAYLOAD_INLINE_CAPACITY + 1];
    };
    unsigned destroyed = 0;
    f.backend.inspectZeroes = true;
    const auto handle = f.reserve<Sensitive>(Capacity::Ordinary, true);
    CHECK(f.manager.construct<Sensitive>(handle, Owner, destroyed) == Result::Ok);
    CHECK(f.manager.publish(handle, Owner) == Result::Ok);
    Manager::UntypedReadLease first, last;
    CHECK(f.manager.read(handle, first) == Result::Ok);
    CHECK(f.manager.read(handle, last) == Result::Ok);
    CHECK(f.manager.release(handle, Owner) == Result::Ok);
    first.reset();
    CHECK(destroyed == 0 && !f.backend.zeroed && f.backend.statistics().allocatedBytes == sizeof(Sensitive));
    const auto* live = last.get<Sensitive>();
    CHECK(live && live->bytes[0] == 0xA6 && live->bytes[sizeof(live->bytes) - 1] == 0xA6);
    last.reset();
    last.reset();
    CHECK(destroyed == 1 && f.backend.zeroed && f.backend.statistics().allocatedBytes == 0);
}
} // namespace

int main() {
    const struct { const char* id; void (*run)(Fixture&); } tests[] = {
        {"PM-01", typed}, {"PM-02", boundaries}, {"PM-03", fallback},
        {"PM-04", saturation}, {"PM-05", stale}, {"PM-06", ownership},
        {"PM-07", invalidTransitions}, {"PM-08", rollback}, {"PM-09", leaseMoves},
        {"PM-10", deferred}, {"PM-11", destruction}, {"PM-12", zeroization},
        {"PM-13", readerLimit}, {"PM-14", allocationFailure}, {"PM-15", lifecycle},
        {"PM-16", concurrent}, {"PM-17", randomized}, {"PM-18", generationWrap},
        {"PM-19", untypedAcquisition}, {"PM-20", untypedWrongType},
        {"PM-21", untypedInvalidHandles}, {"PM-22", untypedNonempty},
        {"PM-23", untypedMoves}, {"PM-24", mixedReaders},
        {"PM-25", mixedReaderLimit}, {"PM-26", untypedSensitiveReclamation}
    };
    bool failed = false;
    for (const auto& test : tests) {
        try {
            Fixture fixture;
            test.run(fixture);
            fixture.recovered();
            std::cout << test.id << " PASS" << std::endl;
        } catch (const std::exception& error) {
            failed = true;
            std::cout << test.id << " FAIL " << error.what() << std::endl;
        }
    }
    return failed ? 1 : 0;
}
