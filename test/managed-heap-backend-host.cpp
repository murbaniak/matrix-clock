#include "src/core/ManagedHeapBackend.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <exception>
#include <iostream>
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
constexpr size_t Budget = MATRIX_PAYLOAD_HEAP_ORDINARY_BUDGET;
constexpr size_t MaxAllocation = MATRIX_PAYLOAD_HEAP_MAX_ALLOCATION;
constexpr size_t RecordCount = PayloadManager::DescriptorCapacity - PayloadManager::LifecycleCapacity;

#define CHECK(condition) do { if (!(condition)) { \
    throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #condition); \
} } while (false)

size_t charge(size_t size, size_t alignment) {
    alignment = std::max(alignment, size_t{8});
    return (size + alignment - 1) / alignment * alignment;
}

unsigned char* take(Backend& backend, size_t size, size_t alignment = 8, Capacity capacity = Ordinary) {
    auto* bytes = static_cast<unsigned char*>(backend.allocate(size, alignment, capacity));
    CHECK(bytes);
    CHECK(reinterpret_cast<uintptr_t>(bytes) % std::max(alignment, size_t{8}) == 0);
    return bytes;
}

void recovered(const Backend& backend, size_t initialLargest) {
    const auto stats = backend.statistics();
    CHECK(stats.allocatedBytes == 0);
    CHECK(stats.largestAllocatableBlock == initialLargest);
}

void basic(Backend& backend) {
    auto* bytes = take(backend, 3712);
    std::fill_n(bytes, 3712, 0xA5);
    CHECK(backend.statistics().allocatedBytes == 3712);
    CHECK(bytes[0] == 0xA5 && bytes[3711] == 0xA5);
    backend.deallocate(bytes, 3712, 8, Ordinary);
}

void alignments(Backend& backend) {
    const std::array<size_t, 4> alignments{8, 16, 32, 64};
    std::array<unsigned char*, 4> blocks{};
    for (size_t i = 0; i < blocks.size(); ++i) {
        blocks[i] = take(backend, 19, alignments[i]);
        std::fill_n(blocks[i], 19, static_cast<unsigned char>(i + 1));
    }
    CHECK(backend.statistics().allocatedBytes == 24 + 32 + 32 + 64);
    for (size_t i = 0; i < blocks.size(); ++i) {
        CHECK(std::all_of(blocks[i], blocks[i] + 19, [&](unsigned char byte) { return byte == i + 1; }));
        backend.deallocate(blocks[i], 19, alignments[i], Ordinary);
    }
}

void invalidRequests(Backend& backend) {
    const auto initial = backend.statistics().largestAllocatableBlock;
    CHECK(!backend.allocate(0, 8, Ordinary));
    CHECK(!backend.allocate(1, 0, Ordinary));
    CHECK(!backend.allocate(16, 24, Ordinary));
    CHECK(!backend.allocate(16, 65536, Ordinary));
    CHECK(!backend.allocate(16, 8, static_cast<Capacity>(255)));
    CHECK(!backend.allocate(16, 16, Lifecycle));
    const auto stats = backend.statistics();
    CHECK(stats.allocationAttempts == 6 && stats.allocationFailures == 6);
    CHECK(stats.peakAllocatedBytes == 0);
    recovered(backend, initial);
    auto* full = take(backend, Budget);
    backend.deallocate(full, Budget, 8, Ordinary);
}

void rounding(Backend& backend) {
    auto* padded = take(backend, 33, 64);
    auto* small = take(backend, 1, 1);
    CHECK(backend.statistics().allocatedBytes == 72);
    CHECK(!backend.allocate(Budget - 71, 8, Ordinary));
    auto* rest = take(backend, Budget - 72);
    CHECK(backend.statistics().allocatedBytes == Budget);
    backend.deallocate(padded, 33, 64, Ordinary);
    backend.deallocate(small, 1, 1, Ordinary);
    backend.deallocate(rest, Budget - 72, 8, Ordinary);
}

void maximum(Backend& backend) {
    CHECK(!backend.allocate(MaxAllocation + 1, 8, Ordinary));
    auto* block = take(backend, MaxAllocation);
    CHECK(backend.statistics().allocatedBytes == 4384);
    backend.deallocate(block, MaxAllocation, 8, Ordinary);
}

void budgetExhaustion(Backend& backend) {
    auto* large = take(backend, 3712);
    auto* remaining = take(backend, Budget - 3712);
    CHECK(backend.statistics().allocatedBytes == 4384);
    CHECK(!backend.allocate(1, 1, Ordinary));
    CHECK(backend.statistics().largestAllocatableBlock == 384);
    backend.deallocate(large, 3712, 8, Ordinary);
    backend.deallocate(remaining, Budget - 3712, 8, Ordinary);
}

void budgetReuse(Backend& backend) {
    constexpr size_t firstSize = 128;
    auto* first = take(backend, firstSize);
    auto* rest = take(backend, Budget - firstSize);
    CHECK(!backend.allocate(8, 8, Ordinary));
    backend.deallocate(first, firstSize, 8, Ordinary);
    CHECK(!backend.allocate(firstSize + 1, 8, Ordinary));
    auto* replacement = take(backend, firstSize);
    CHECK(backend.statistics().allocatedBytes == Budget);
    backend.deallocate(rest, Budget - firstSize, 8, Ordinary);
    backend.deallocate(replacement, firstSize, 8, Ordinary);
    auto* full = take(backend, Budget);
    backend.deallocate(full, Budget, 8, Ordinary);
}

void recordExhaustion(Backend& backend) {
    std::array<unsigned char*, RecordCount> blocks{};
    for (size_t i = 0; i < blocks.size(); ++i) {
        blocks[i] = take(backend, 1, 1);
        CHECK(std::find(blocks.begin(), blocks.begin() + i, blocks[i]) == blocks.begin() + i);
        *blocks[i] = static_cast<unsigned char>(i);
    }
    CHECK(backend.statistics().allocatedBytes == RecordCount * 8);
    CHECK(backend.statistics().allocatedBytes + 8 <= Budget);
    CHECK(backend.statistics().largestAllocatableBlock == 384);
    for (size_t attempt = 0; attempt < RecordCount; ++attempt) {
        CHECK(!backend.allocate(1, 1, Ordinary));
    }
    CHECK(backend.statistics().allocatedBytes == RecordCount * 8);
    backend.deallocate(blocks.front(), 1, 1, Ordinary);
    CHECK(backend.statistics().largestAllocatableBlock == Budget - (RecordCount - 1) * 8);
    blocks.front() = take(backend, 1, 1);
    *blocks.front() = 0;
    CHECK(!backend.allocate(1, 1, Ordinary));
    for (size_t i = 0; i < blocks.size(); ++i) {
        CHECK(*blocks[i] == static_cast<unsigned char>(i));
        backend.deallocate(blocks[i], 1, 1, Ordinary);
    }
}

void lifecycleIsolation(Backend& backend) {
    auto* full = take(backend, Budget);
    CHECK(!backend.allocate(8, 8, Ordinary));
    auto* small = take(backend, 96, 8, Lifecycle);
    auto* large = take(backend, 384, 8, Lifecycle);
    CHECK(backend.statistics().allocatedBytes == Budget + 480);
    CHECK(backend.statistics().largestAllocatableBlock == 0);
    CHECK(!backend.allocate(8, 8, Lifecycle));
    backend.deallocate(full, Budget, 8, Ordinary);
    CHECK(!backend.allocate(8, 8, Lifecycle));
    backend.deallocate(small, 96, 8, Lifecycle);
    backend.deallocate(large, 384, 8, Lifecycle);
}

void lifecycleReuse(Backend& backend) {
    auto* small = take(backend, 1, 1, Lifecycle);
    CHECK(backend.statistics().allocatedBytes == 96);
    auto* fallback = take(backend, 1, 1, Lifecycle);
    CHECK(backend.statistics().allocatedBytes == 480);
    CHECK(!backend.allocate(1, 1, Lifecycle));
    backend.deallocate(small, 1, 1, Lifecycle);
    CHECK(!backend.allocate(97, 8, Lifecycle));
    auto* smallAgain = take(backend, 96, 8, Lifecycle);
    CHECK(smallAgain == small);
    backend.deallocate(fallback, 1, 1, Lifecycle);
    auto* largeAgain = take(backend, 384, 8, Lifecycle);
    CHECK(largeAgain == fallback);
    backend.deallocate(smallAgain, 96, 8, Lifecycle);
    backend.deallocate(largeAgain, 384, 8, Lifecycle);
}

void invalidFrees(Backend& backend) {
    auto* ordinary = take(backend, 24, 16);
    auto* protectedBlock = take(backend, 96, 8, Lifecycle);
    const auto freedAddress = reinterpret_cast<uintptr_t>(ordinary);
    std::fill_n(ordinary, 24, 0x7A);
    std::fill_n(protectedBlock, 96, 0xB2);
    int foreign = 0;
    backend.deallocate(&foreign, 24, 16, Ordinary);
    backend.deallocate(nullptr, 24, 16, Ordinary);
    backend.deallocate(ordinary + 1, 24, 16, Ordinary);
    backend.deallocate(ordinary + 16, 8, 16, Ordinary);
    backend.deallocate(ordinary, 25, 16, Ordinary);
    backend.deallocate(ordinary, 24, 8, Ordinary);
    backend.deallocate(ordinary, 24, 16, Lifecycle);
    backend.deallocate(ordinary, 24, 16, static_cast<Capacity>(255));
    backend.deallocate(protectedBlock, 96, 8, Ordinary);
    backend.deallocate(protectedBlock, 95, 8, Lifecycle);
    CHECK(backend.statistics().allocatedBytes == 32 + 96);
    CHECK(std::all_of(ordinary, ordinary + 24, [](unsigned char byte) { return byte == 0x7A; }));
    CHECK(std::all_of(protectedBlock, protectedBlock + 96, [](unsigned char byte) { return byte == 0xB2; }));
    backend.deallocate(ordinary, 24, 16, Ordinary);
    backend.deallocate(reinterpret_cast<void*>(freedAddress), 24, 16, Ordinary);
    CHECK(backend.statistics().allocatedBytes == 96);
    backend.deallocate(protectedBlock, 96, 8, Lifecycle);
    backend.deallocate(protectedBlock, 96, 8, Lifecycle);
}

void statistics(Backend& backend) {
    const auto initial = backend.statistics();
    CHECK(initial.largestAllocatableBlock == 4384);
    CHECK(initial.allocatedBytes == 0 && initial.peakAllocatedBytes == 0);
    CHECK(initial.allocationAttempts == 0 && initial.allocationFailures == 0);
    auto* ordinary = take(backend, 17, 32);
    auto* protectedBlock = take(backend, 97, 8, Lifecycle);
    CHECK(!backend.allocate(97, 8, Lifecycle));
    auto stats = backend.statistics();
    CHECK(stats.allocatedBytes == 416 && stats.peakAllocatedBytes == 416);
    CHECK(stats.largestAllocatableBlock == Budget - 32);
    CHECK(stats.allocationAttempts == 3 && stats.allocationFailures == 1);
    backend.deallocate(ordinary, 17, 32, Ordinary);
    stats = backend.statistics();
    CHECK(stats.allocatedBytes == 384 && stats.peakAllocatedBytes == 416);
    CHECK(stats.largestAllocatableBlock == initial.largestAllocatableBlock);
    backend.deallocate(protectedBlock, 97, 8, Lifecycle);
    CHECK(backend.statistics().peakAllocatedBytes == 416);
}

template<size_t Count, class Work>
void runTogether(Work work) {
    std::atomic<size_t> ready{0};
    std::atomic<bool> start{false};
    std::array<std::exception_ptr, Count> errors{};
    std::array<std::thread, Count> threads;
    try {
        for (size_t i = 0; i < Count; ++i) {
            threads[i] = std::thread([&, i] {
                ++ready;
                while (!start) {
                    std::this_thread::yield();
                }
                try {
                    work(i);
                } catch (...) {
                    errors[i] = std::current_exception();
                }
            });
        }
    } catch (...) {
        start = true;
        for (auto& thread : threads) {
            if (thread.joinable()) {
                thread.join();
            }
        }
        throw;
    }
    while (ready != Count) {
        std::this_thread::yield();
    }
    start = true;
    for (auto& thread : threads) {
        thread.join();
    }
    for (const auto& error : errors) {
        if (error) {
            std::rethrow_exception(error);
        }
    }
}

struct Block {
    unsigned char* bytes;
    size_t size;
    size_t alignment;
    Capacity capacity;
    unsigned char marker;
};

size_t accounted(const Block& block) {
    if (block.capacity == Ordinary) {
        return charge(block.size, block.alignment);
    }
    // Lifecycle callers in the range checks use 384-byte requests.
    return 384;
}

void checkDisjoint(const Block& a, const Block& b) {
    const auto first = reinterpret_cast<uintptr_t>(a.bytes);
    const auto second = reinterpret_cast<uintptr_t>(b.bytes);
    CHECK(first + accounted(a) <= second || second + accounted(b) <= first);
}

void checkContents(const Block& block) {
    CHECK(std::all_of(block.bytes, block.bytes + block.size,
                      [&](unsigned char byte) { return byte == block.marker; }));
}

void concurrentBudget(Backend& backend) {
    constexpr size_t contenders = 8;
    constexpr size_t size = 1096;
    constexpr unsigned rounds = 20;
    const auto initial = backend.statistics().largestAllocatableBlock;
    for (unsigned round = 0; round < rounds; ++round) {
        std::array<unsigned char*, contenders> pointers{};
        runTogether<contenders>([&](size_t i) {
            pointers[i] = static_cast<unsigned char*>(backend.allocate(size, 8, Ordinary));
            CHECK(backend.statistics().allocatedBytes <= Budget);
        });
        std::vector<Block> live;
        for (size_t i = 0; i < pointers.size(); ++i) {
            if (pointers[i]) {
                const Block block{pointers[i], size, 8, Ordinary, static_cast<unsigned char>(i + 1)};
                for (const auto& other : live) {
                    checkDisjoint(block, other);
                }
                std::fill_n(block.bytes, block.size, block.marker);
                live.push_back(block);
            }
        }
        CHECK(live.size() == 4);
        CHECK(backend.statistics().allocatedBytes == Budget);
        CHECK(backend.statistics().peakAllocatedBytes == Budget);
        for (const auto& block : live) {
            checkContents(block);
            backend.deallocate(block.bytes, size, 8, Ordinary);
        }
        recovered(backend, initial);
    }
    const auto stats = backend.statistics();
    CHECK(stats.allocationAttempts == contenders * rounds && stats.allocationFailures == 4 * rounds);
}

void concurrentDuplicateFree(Backend& backend) {
    auto* guard = take(backend, 64);
    std::fill_n(guard, 64, 0x83);
    for (unsigned round = 0; round < 20; ++round) {
        const auto address = reinterpret_cast<uintptr_t>(take(backend, 1024, 32));
        runTogether<6>([&](size_t) {
            backend.deallocate(reinterpret_cast<void*>(address), 1024, 32, Ordinary);
        });
        CHECK(backend.statistics().allocatedBytes == 64);
        CHECK(backend.statistics().largestAllocatableBlock == Budget - 64);
        CHECK(std::all_of(guard, guard + 64, [](unsigned char byte) { return byte == 0x83; }));
    }
    backend.deallocate(guard, 64, 8, Ordinary);
}

void randomized(Backend& backend) {
    std::mt19937 rng(0x4D481501);
    std::vector<Block> live;
    size_t total = 0;
    for (size_t step = 0; step < 5000; ++step) {
        if (!live.empty() && rng() % 5 < 2) {
            const auto index = rng() % live.size();
            const auto block = live[index];
            checkContents(block);
            backend.deallocate(block.bytes, block.size, block.alignment, block.capacity);
            total -= accounted(block);
            live.erase(live.begin() + index);
        } else {
            const auto capacity = rng() % 5 == 0 ? Lifecycle : Ordinary;
            const size_t size = capacity == Lifecycle ? 384 : 1 + rng() % 640;
            const size_t align = capacity == Lifecycle ? 8 : size_t{8} << (rng() % 4);
            auto* bytes = static_cast<unsigned char*>(backend.allocate(size, align, capacity));
            if (bytes) {
                CHECK(reinterpret_cast<uintptr_t>(bytes) % align == 0);
                const Block block{bytes, size, align, capacity, static_cast<unsigned char>(step)};
                for (const auto& other : live) {
                    checkDisjoint(block, other);
                    checkContents(other);
                }
                std::fill_n(bytes, size, block.marker);
                total += accounted(block);
                live.push_back(block);
            }
        }
        CHECK(backend.statistics().allocatedBytes == total);
    }
    for (const auto& block : live) {
        checkContents(block);
        backend.deallocate(block.bytes, block.size, block.alignment, block.capacity);
    }
    const auto stats = backend.statistics();
    CHECK(stats.allocationFailures > 0 && stats.allocationAttempts > stats.allocationFailures);
}

class ObservingBackend final : public Backend {
public:
    explicit ObservingBackend(Backend& backend) : backend_(backend) {}

    void* allocate(size_t size, size_t alignment, Capacity capacity) noexcept override {
        return backend_.allocate(size, alignment, capacity);
    }

    void deallocate(void* storage, size_t size, size_t alignment, Capacity capacity) noexcept override {
        const auto* bytes = static_cast<const unsigned char*>(storage);
        ++releases;
        allZero = allZero && std::all_of(bytes, bytes + size, [](unsigned char byte) { return byte == 0; });
        backend_.deallocate(storage, size, alignment, capacity);
    }

    Statistics statistics() const noexcept override { return backend_.statistics(); }

    unsigned releases = 0;
    bool allZero = true;

private:
    Backend& backend_;
};

void managerIntegration(Backend& backend) {
    using Manager = PayloadManager;
    using Result = Manager::Result;
    constexpr Manager::Owner owner = 1;
    const auto initial = backend.statistics().largestAllocatableBlock;
    {
        // Direct integration checks storage selection and a lease outliving the owner.
        Manager manager(backend);
        Manager::Handle handle, markerHandle;
        CHECK(manager.reserve<unsigned>(owner, Ordinary, false, handle) == Result::Ok);
        CHECK(manager.construct<unsigned>(handle, owner, 0x5342u) == Result::Ok);
        CHECK(manager.publish(handle, owner) == Result::Ok);
        Manager::ReadLease<unsigned> lease;
        CHECK(manager.read(handle, lease) == Result::Ok);
        CHECK(manager.release(handle, owner) == Result::Ok);
        CHECK(manager.reserve<unsigned>(owner, Lifecycle, false, markerHandle) == Result::Ok);
        CHECK(manager.rollback(markerHandle, owner) == Result::Ok);
        CHECK(*lease == 0x5342u);
        constexpr bool usesInline = MATRIX_PAYLOAD_SMALL_FAST_PATH &&
                                    sizeof(unsigned) <= MATRIX_PAYLOAD_INLINE_CAPACITY;
        CHECK(backend.statistics().allocatedBytes == (usesInline ? 0 : charge(sizeof(unsigned), alignof(unsigned))));
        lease.reset();
        CHECK(manager.diagnostics().inUse == 0);
    }
    recovered(backend, initial);

    // Observe a backend-backed secret just before forwarding deallocation.
    // The secret is deliberately larger than the inline limit in both modes.
    struct Secret { unsigned char bytes[MATRIX_PAYLOAD_INLINE_CAPACITY + 1]; };
    ObservingBackend observer(backend);
    Manager manager(observer);
    Secret secret;
    std::fill_n(secret.bytes, sizeof(secret.bytes), 0xA6);
    Manager::Handle handle;
    CHECK(manager.reserve<Secret>(owner, Ordinary, true, handle) == Result::Ok);
    CHECK(manager.construct<Secret>(handle, owner, secret) == Result::Ok);
    CHECK(manager.publish(handle, owner) == Result::Ok);
    Manager::ReadLease<Secret> lease;
    CHECK(manager.read(handle, lease) == Result::Ok);
    CHECK(manager.release(handle, owner) == Result::Ok);
    CHECK(observer.releases == 0);
    CHECK(std::all_of(lease->bytes, lease->bytes + sizeof(secret.bytes),
                      [](unsigned char byte) { return byte == 0xA6; }));
    lease.reset();
    CHECK(observer.releases == 1 && observer.allZero);
    CHECK(manager.diagnostics().inUse == 0 && manager.diagnostics().backendStorage.inUse == 0);
}
} // namespace

int main() {
    const struct { const char* id; void (*run)(Backend&); } tests[] = {
        {"MH-01", basic}, {"MH-02", alignments}, {"MH-03", invalidRequests},
        {"MH-04", rounding}, {"MH-05", maximum}, {"MH-06", budgetExhaustion},
        {"MH-07", budgetReuse}, {"MH-08", recordExhaustion}, {"MH-09", lifecycleIsolation},
        {"MH-10", lifecycleReuse}, {"MH-11", invalidFrees}, {"MH-12", statistics},
        {"MH-13", concurrentBudget}, {"MH-14", concurrentDuplicateFree},
        {"MH-15", randomized}, {"MH-16", managerIntegration}
    };
    bool failed = false;
    for (const auto& test : tests) {
        try {
            ManagedHeapBackend backend;
            const auto initial = backend.statistics().largestAllocatableBlock;
            test.run(backend);
            recovered(backend, initial);
            std::cout << test.id << " PASS" << std::endl;
        } catch (const std::exception& error) {
            failed = true;
            std::cout << test.id << " FAIL " << error.what() << std::endl;
        }
    }
    return failed ? 1 : 0;
}
