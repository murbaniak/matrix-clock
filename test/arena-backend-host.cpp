#include "src/core/ArenaBackend.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <exception>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using Backend = PayloadAllocationBackend;
using Capacity = PayloadCapacity;
constexpr auto Ordinary = Capacity::Ordinary;
constexpr auto Lifecycle = Capacity::Lifecycle;
constexpr size_t LifecycleBytes = MATRIX_PAYLOAD_ARENA_LIFECYCLE_CAPACITY;
constexpr size_t OrdinaryBytes = MATRIX_PAYLOAD_ARENA_CAPACITY - LifecycleBytes;

#define CHECK(condition) do { if (!(condition)) { \
    throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #condition); \
} } while (false)

size_t rounded(size_t size) {
    return (size + 7) / 8 * 8;
}

unsigned char* take(Backend& backend, size_t size, size_t alignment = 8, Capacity capacity = Ordinary) {
    auto* bytes = static_cast<unsigned char*>(backend.allocate(size, alignment, capacity));
    CHECK(bytes);
    CHECK(reinterpret_cast<uintptr_t>(bytes) % std::max(size_t{8}, alignment) == 0);
    return bytes;
}

void recovered(const Backend& backend) {
    const auto stats = backend.statistics();
    CHECK(stats.allocatedBytes == 0);
    CHECK(stats.largestAllocatableBlock == std::max(OrdinaryBytes, LifecycleBytes));
}

void rounding(Backend& backend) {
    auto* first = take(backend, 1, 1);
    auto* second = take(backend, 9, 2);
    CHECK(second == first + 8);
    CHECK(backend.statistics().allocatedBytes == 24);
    backend.deallocate(first, 1, 1, Ordinary);
    CHECK(backend.statistics().allocatedBytes == 16);
    backend.deallocate(second, 9, 2, Ordinary);
}

void alignment(Backend& backend) {
    auto* anchor = take(backend, 3);
    std::array<unsigned char*, 3> blocks{};
    const std::array<size_t, 3> alignments{16, 32, 64};
    for (size_t i = 0; i < blocks.size(); ++i) {
        blocks[i] = take(backend, 13, alignments[i]);
        std::fill_n(blocks[i], 13, static_cast<unsigned char>(i + 1));
    }
    CHECK(backend.statistics().allocatedBytes == 56);
    for (size_t i = 0; i < blocks.size(); ++i) {
        CHECK(std::all_of(blocks[i], blocks[i] + 13, [&](unsigned char byte) { return byte == i + 1; }));
        backend.deallocate(blocks[i], 13, alignments[i], Ordinary);
    }
    backend.deallocate(anchor, 3, 8, Ordinary);
}

void invalidRequests(Backend& backend) {
    CHECK(!backend.allocate(0, 8, Ordinary));
    CHECK(!backend.allocate(std::numeric_limits<size_t>::max(), 8, Ordinary));
    CHECK(!backend.allocate(1, 0, Ordinary));
    CHECK(!backend.allocate(1, 24, Ordinary));
    CHECK(!backend.allocate(1, 8, static_cast<Capacity>(255)));
    CHECK(!backend.allocate(LifecycleBytes + 1, 8, Lifecycle));
    const auto stats = backend.statistics();
    CHECK(stats.allocationAttempts == 6 && stats.allocationFailures == 6);
    CHECK(stats.peakAllocatedBytes == 0);
}

void firstFit(Backend& backend) {
    auto* first = take(backend, 32);
    auto* middle = take(backend, 8);
    auto* later = take(backend, 16);
    auto* guard = take(backend, 8);
    backend.deallocate(first, 32, 8, Ordinary);
    backend.deallocate(later, 16, 8, Ordinary);
    auto* split = take(backend, 16);
    auto* tail = take(backend, 16);
    CHECK(split == first && tail == first + 16);
    CHECK(take(backend, 16) == later);
    backend.deallocate(split, 16, 8, Ordinary);
    backend.deallocate(tail, 16, 8, Ordinary);
    backend.deallocate(middle, 8, 8, Ordinary);
    backend.deallocate(later, 16, 8, Ordinary);
    backend.deallocate(guard, 8, 8, Ordinary);
}

void alignmentGaps(Backend& backend) {
    auto* base = take(backend, 8);
    const auto baseAddress = reinterpret_cast<uintptr_t>(base);
    backend.deallocate(base, 8, 8, Ordinary);
    // Position the next free byte at address 8 modulo 64 regardless of host layout.
    size_t anchorSize = (72 - baseAddress % 64) % 64;
    if (anchorSize == 0) {
        anchorSize = 64;
    }
    auto* anchor = take(backend, anchorSize);
    auto* aligned = take(backend, 9, 64);
    auto* leading = take(backend, 56);
    auto* trailing = take(backend, 8);
    CHECK(leading == anchor + anchorSize && aligned == leading + 56);
    CHECK(trailing == aligned + 16);
    CHECK(backend.statistics().allocatedBytes == anchorSize + 56 + 16 + 8);
    backend.deallocate(aligned, 9, 64, Ordinary);
    backend.deallocate(leading, 56, 8, Ordinary);
    backend.deallocate(trailing, 8, 8, Ordinary);
    backend.deallocate(anchor, anchorSize, 8, Ordinary);
}

void exactFit(Backend& backend) {
    auto* full = take(backend, OrdinaryBytes);
    CHECK(!backend.allocate(1, 8, Ordinary));
    CHECK(backend.statistics().largestAllocatableBlock == LifecycleBytes);
    auto* protectedBlock = take(backend, LifecycleBytes, 8, Lifecycle);
    CHECK(!backend.allocate(1, 8, Lifecycle));
    CHECK(backend.statistics().largestAllocatableBlock == 0);
    backend.deallocate(full, OrdinaryBytes, 8, Ordinary);
    backend.deallocate(protectedBlock, LifecycleBytes, 8, Lifecycle);
}

void coalescePair(Backend& backend, bool preceding) {
    auto* left = take(backend, 32);
    auto* right = take(backend, 32);
    auto* guard = take(backend, OrdinaryBytes - 64);
    backend.deallocate(preceding ? left : right, 32, 8, Ordinary);
    CHECK(!backend.allocate(64, 8, Ordinary));
    backend.deallocate(preceding ? right : left, 32, 8, Ordinary);
    auto* merged = take(backend, 64);
    CHECK(merged == left);
    backend.deallocate(merged, 64, 8, Ordinary);
    backend.deallocate(guard, OrdinaryBytes - 64, 8, Ordinary);
}

void coalescePreceding(Backend& backend) {
    coalescePair(backend, true);
}

void coalesceFollowing(Backend& backend) {
    coalescePair(backend, false);
}

void coalesceBoth(Backend& backend) {
    auto* left = take(backend, 32);
    auto* middle = take(backend, 32);
    auto* right = take(backend, 32);
    auto* guard = take(backend, OrdinaryBytes - 96);
    backend.deallocate(left, 32, 8, Ordinary);
    backend.deallocate(right, 32, 8, Ordinary);
    CHECK(!backend.allocate(64, 8, Ordinary));
    backend.deallocate(middle, 32, 8, Ordinary);
    auto* merged = take(backend, 96);
    CHECK(merged == left);
    backend.deallocate(merged, 96, 8, Ordinary);
    backend.deallocate(guard, OrdinaryBytes - 96, 8, Ordinary);
}

void fragmentation(Backend& backend) {
    const size_t quarter = OrdinaryBytes / 32 * 8;
    const size_t lastSize = OrdinaryBytes - 3 * quarter;
    auto* first = take(backend, quarter);
    auto* second = take(backend, quarter);
    auto* third = take(backend, quarter);
    auto* last = take(backend, lastSize);
    std::fill_n(second, quarter, 0xA5);
    std::fill_n(last, lastSize, 0x52);
    backend.deallocate(first, quarter, 8, Ordinary);
    backend.deallocate(third, quarter, 8, Ordinary);
    CHECK(backend.statistics().largestAllocatableBlock == quarter);
    CHECK(!backend.allocate(quarter + 8, 8, Ordinary));
    auto* reused = take(backend, quarter);
    CHECK(reused == first);
    CHECK(std::all_of(second, second + quarter, [](unsigned char byte) { return byte == 0xA5; }));
    CHECK(std::all_of(last, last + lastSize, [](unsigned char byte) { return byte == 0x52; }));
    backend.deallocate(second, quarter, 8, Ordinary);
    backend.deallocate(last, lastSize, 8, Ordinary);
    backend.deallocate(reused, quarter, 8, Ordinary);
    auto* full = take(backend, OrdinaryBytes);
    backend.deallocate(full, OrdinaryBytes, 8, Ordinary);
}

void lifecycleIsolation(Backend& backend) {
    auto* large = take(backend, 3712);
    auto* rest = take(backend, OrdinaryBytes - 3712);
    CHECK(!backend.allocate(8, 8, Ordinary));
    auto* request = take(backend, 96, 8, Lifecycle);
    auto* response = take(backend, 384, 8, Lifecycle);
    CHECK(response == request + 96);
    CHECK(!backend.allocate(8, 8, Lifecycle));
    CHECK(backend.statistics().largestAllocatableBlock == 0);
    backend.deallocate(large, 3712, 8, Ordinary);
    CHECK(!backend.allocate(8, 8, Lifecycle));
    backend.deallocate(rest, OrdinaryBytes - 3712, 8, Ordinary);
    backend.deallocate(request, 96, 8, Lifecycle);
    backend.deallocate(response, 384, 8, Lifecycle);
    CHECK(!backend.allocate(LifecycleBytes + 8, 8, Lifecycle));
}

void invalidFrees(Backend& backend) {
    auto* block = take(backend, 24);
    auto* guard = take(backend, 24);
    std::fill_n(block, 24, 0xB2);
    auto expectUnchanged = [&](void* address, size_t size, size_t align, Capacity region) {
        backend.deallocate(address, size, align, region);
        CHECK(backend.statistics().allocatedBytes == 48);
    };
    int foreign = 0;
    expectUnchanged(&foreign, 24, 8, Ordinary);
    expectUnchanged(nullptr, 24, 8, Ordinary);
    expectUnchanged(block + 1, 24, 8, Ordinary);
    expectUnchanged(block + 8, 16, 8, Ordinary);
    expectUnchanged(block, 24, 8, Lifecycle);
    expectUnchanged(block, 24, 8, static_cast<Capacity>(255));
    expectUnchanged(block, 16, 8, Ordinary);
    expectUnchanged(block, 25, 8, Ordinary);
    expectUnchanged(block, 24, 3, Ordinary);
    CHECK(std::all_of(block, block + 24, [](unsigned char byte) { return byte == 0xB2; }));
    backend.deallocate(block, 24, 8, Ordinary);
    backend.deallocate(block, 24, 8, Ordinary);
    CHECK(backend.statistics().allocatedBytes == 24);
    backend.deallocate(guard, 24, 8, Ordinary);
    backend.deallocate(guard, 24, 8, Ordinary);
}

void statistics(Backend& backend) {
    auto* first = take(backend, 17);
    auto* second = take(backend, 1, 8, Lifecycle);
    CHECK(!backend.allocate(LifecycleBytes, 8, Lifecycle));
    auto stats = backend.statistics();
    CHECK(stats.allocatedBytes == 32 && stats.peakAllocatedBytes == 32);
    CHECK(stats.largestAllocatableBlock == OrdinaryBytes - 24);
    CHECK(stats.allocationAttempts == 3 && stats.allocationFailures == 1);
    backend.deallocate(first, 17, 8, Ordinary);
    CHECK(backend.statistics().allocatedBytes == 8);
    backend.deallocate(second, 1, 8, Lifecycle);
    stats = backend.statistics();
    CHECK(stats.peakAllocatedBytes == 32 && stats.largestAllocatableBlock == OrdinaryBytes);
}

struct Allocation {
    unsigned char* bytes;
    size_t size;
    size_t alignment;
    Capacity capacity;
    unsigned char marker;
};

void checkDisjoint(const Allocation& a, const Allocation& b) {
    const auto first = reinterpret_cast<uintptr_t>(a.bytes);
    const auto second = reinterpret_cast<uintptr_t>(b.bytes);
    CHECK(first + rounded(a.size) <= second || second + rounded(b.size) <= first);
}

void checkContents(const Allocation& block) {
    CHECK(std::all_of(block.bytes, block.bytes + block.size,
                      [&](unsigned char byte) { return byte == block.marker; }));
}

void concurrent(Backend& backend) {
    std::atomic<unsigned> ready{0};
    std::atomic<bool> start{false};
    std::array<std::thread, 4> workers;
    std::array<std::exception_ptr, 4> failures{};
    std::mutex tracking;
    std::vector<Allocation> active;
    active.reserve(workers.size());
    for (size_t i = 0; i < workers.size(); ++i) {
        workers[i] = std::thread([&, i] {
            ++ready;
            while (!start) {
                std::this_thread::yield();
            }
            try {
                const auto capacity = i == 0 ? Lifecycle : Ordinary;
                for (size_t step = 0; step < 350; ++step) {
                    const size_t size = 9 + (step + i * 7) % 80;
                    const size_t align = size_t{8} << (step % 4);
                    Allocation block{take(backend, size, align, capacity), size, align, capacity,
                                     static_cast<unsigned char>(i * 53 + step)};
                    {
                        const std::lock_guard<std::mutex> lock(tracking);
                        for (const auto& other : active) {
                            checkDisjoint(block, other);
                        }
                        active.push_back(block);
                    }
                    std::fill_n(block.bytes, size, block.marker);
                    std::this_thread::yield();
                    checkContents(block);
                    {
                        const std::lock_guard<std::mutex> lock(tracking);
                        const auto found = std::find_if(active.begin(), active.end(), [&](const Allocation& other) {
                            return other.bytes == block.bytes;
                        });
                        CHECK(found != active.end());
                        active.erase(found);
                    }
                    backend.deallocate(block.bytes, size, align, capacity);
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
    CHECK(active.empty());
    const auto stats = backend.statistics();
    CHECK(stats.allocationAttempts == workers.size() * 350 && stats.allocationFailures == 0);
}

void randomized(Backend& backend) {
    std::mt19937 rng(0x41421501);
    std::vector<Allocation> live;
    size_t charged = 0;
    for (size_t step = 0; step < 6000; ++step) {
        if (!live.empty() && rng() % 5 < 2) {
            const auto index = rng() % live.size();
            const auto block = live[index];
            checkContents(block);
            backend.deallocate(block.bytes, block.size, block.alignment, block.capacity);
            charged -= rounded(block.size);
            live.erase(live.begin() + index);
        } else {
            const auto capacity = rng() % 4 == 0 ? Lifecycle : Ordinary;
            const size_t size = 1 + rng() % 320;
            const size_t align = size_t{8} << (rng() % 4);
            auto* bytes = static_cast<unsigned char*>(backend.allocate(size, align, capacity));
            if (bytes) {
                CHECK(reinterpret_cast<uintptr_t>(bytes) % align == 0);
                const Allocation block{bytes, size, align, capacity, static_cast<unsigned char>(step)};
                for (const auto& other : live) {
                    checkDisjoint(block, other);
                    checkContents(other);
                }
                std::fill_n(bytes, size, block.marker);
                live.push_back(block);
                charged += rounded(size);
            }
        }
        CHECK(backend.statistics().allocatedBytes == charged);
    }
    for (const auto& block : live) {
        checkContents(block);
        backend.deallocate(block.bytes, block.size, block.alignment, block.capacity);
    }
    const auto stats = backend.statistics();
    CHECK(stats.allocationFailures > 0 && stats.allocationAttempts > stats.allocationFailures);
    recovered(backend);
    lifecycleIsolation(backend);
}

void managerIntegration(Backend& backend) {
    using Manager = PayloadManager;
    using Result = Manager::Result;
    struct Secret { unsigned char bytes[MATRIX_PAYLOAD_INLINE_CAPACITY + 1]; };
    constexpr Manager::Owner owner = 1;
    Manager manager(backend);
    Manager::Handle secretHandle, markerHandle;
    Secret secret;
    std::fill_n(secret.bytes, sizeof(secret.bytes), 0xD4);
    CHECK(manager.reserve<Secret>(owner, Ordinary, true, secretHandle) == Result::Ok);
    CHECK(manager.construct<Secret>(secretHandle, owner, secret) == Result::Ok);
    CHECK(manager.publish(secretHandle, owner) == Result::Ok);
    Manager::ReadLease<Secret> lease;
    CHECK(manager.read(secretHandle, lease) == Result::Ok);
    const auto secretAddress = reinterpret_cast<uintptr_t>(lease.get());

    CHECK(manager.reserve<unsigned char>(owner, Lifecycle, false, markerHandle) == Result::Ok);
    CHECK(manager.construct<unsigned char>(markerHandle, owner, 0x42) == Result::Ok);
    CHECK(manager.publish(markerHandle, owner) == Result::Ok);
    Manager::ReadLease<unsigned char> marker;
    CHECK(manager.read(markerHandle, marker) == Result::Ok && *marker == 0x42);
    constexpr bool inlineMarker = MATRIX_PAYLOAD_SMALL_FAST_PATH != 0;
    const auto usage = manager.diagnostics();
    CHECK(usage.inlineStorage.inUse == (inlineMarker ? 1 : 0));
    CHECK(usage.backendStorage.inUse == (inlineMarker ? 1 : 2));
    CHECK(backend.statistics().allocatedBytes == rounded(sizeof(Secret)) + (inlineMarker ? 0 : 8));
    marker.reset();
    CHECK(manager.release(markerHandle, owner) == Result::Ok);

    CHECK(manager.release(secretHandle, owner) == Result::Ok);
    CHECK(backend.statistics().allocatedBytes == rounded(sizeof(Secret)));
    CHECK(std::all_of(lease->bytes, lease->bytes + sizeof(secret.bytes),
                      [](unsigned char byte) { return byte == 0xD4; }));
    lease.reset();
    const auto released = manager.diagnostics();
    CHECK(released.inUse == 0 && released.lifecycleInUse == 0);
    CHECK(released.inlineStorage.inUse == 0 && released.backendStorage.inUse == 0);
    recovered(backend);

    // Reacquire raw storage through the backend before inspecting its bytes.
    auto* reused = take(backend, sizeof(Secret), alignof(Secret));
    CHECK(reinterpret_cast<uintptr_t>(reused) == secretAddress);
    CHECK(std::all_of(reused, reused + sizeof(Secret), [](unsigned char byte) { return byte == 0; }));
    backend.deallocate(reused, sizeof(Secret), alignof(Secret), Ordinary);
}
} // namespace

int main() {
    const struct { const char* id; void (*run)(Backend&); } tests[] = {
        {"AB-01", rounding}, {"AB-02", alignment}, {"AB-03", invalidRequests},
        {"AB-04", firstFit}, {"AB-05", alignmentGaps}, {"AB-06", exactFit},
        {"AB-07", coalescePreceding}, {"AB-08", coalesceFollowing}, {"AB-09", coalesceBoth},
        {"AB-10", fragmentation}, {"AB-11", lifecycleIsolation}, {"AB-12", invalidFrees},
        {"AB-13", statistics}, {"AB-14", concurrent}, {"AB-15", randomized},
        {"AB-16", managerIntegration}
    };
    bool failed = false;
    for (const auto& test : tests) {
        try {
            ArenaBackend backend;
            test.run(backend);
            recovered(backend);
            std::cout << test.id << " PASS" << std::endl;
        } catch (const std::exception& error) {
            failed = true;
            std::cout << test.id << " FAIL " << error.what() << std::endl;
        }
    }
    return failed ? 1 : 0;
}
