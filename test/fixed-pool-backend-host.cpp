#include "src/core/FixedPoolBackend.h"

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
using Capacity = PayloadCapacity;
constexpr auto Ordinary = Capacity::Ordinary;
constexpr auto Lifecycle = Capacity::Lifecycle;

#define CHECK(condition) do { if (!(condition)) { \
    throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #condition); \
} } while (false)

void recovered(const PayloadAllocationBackend& backend) {
    const auto stats = backend.statistics();
    CHECK(stats.allocatedBytes == 0);
    CHECK(stats.largestAllocatableBlock == 3712);
}

void smallest(PayloadAllocationBackend& backend) {
    auto* small = backend.allocate(1, 1, Ordinary);
    CHECK(small && backend.statistics().allocatedBytes == 96);
    auto* medium = backend.allocate(97, 2, Ordinary);
    CHECK(medium && backend.statistics().allocatedBytes == 96 + 384);
    auto* large = backend.allocate(385, 4, Ordinary);
    CHECK(large && backend.statistics().allocatedBytes == 96 + 384 + 3712);
    backend.deallocate(small, 1, 1, Ordinary);
    backend.deallocate(medium, 97, 2, Ordinary);
    backend.deallocate(large, 385, 4, Ordinary);
}

void boundaries(PayloadAllocationBackend& backend) {
    for (size_t size : {96u, 384u, 3712u}) {
        auto* block = backend.allocate(size, 8, Ordinary);
        CHECK(block && reinterpret_cast<uintptr_t>(block) % 8 == 0);
        CHECK(backend.statistics().allocatedBytes == size);
        backend.deallocate(block, size, 8, Ordinary);
    }
    CHECK(!backend.allocate(3713, 8, Ordinary));
    CHECK(!backend.allocate(1, 16, Ordinary));
    CHECK(!backend.allocate(1, 3, Ordinary));
    CHECK(!backend.allocate(1, 0, Ordinary));
    CHECK(!backend.allocate(0, 1, Ordinary));
    CHECK(backend.statistics().allocationFailures == 5);
}

std::array<void*, 5> fillOrdinary(PayloadAllocationBackend& backend) {
    std::array<void*, 5> blocks{};
    constexpr std::array<size_t, 5> expected{96, 192, 288, 672, 4384};
    for (size_t i = 0; i < blocks.size(); ++i) {
        blocks[i] = backend.allocate(96, 8, Ordinary);
        CHECK(blocks[i]);
        CHECK(backend.statistics().allocatedBytes == expected[i]);
    }
    CHECK(!backend.allocate(1, 1, Ordinary));
    return blocks;
}

void exhaustion(PayloadAllocationBackend& backend) {
    const auto blocks = fillOrdinary(backend);
    for (auto* block : blocks) {
        backend.deallocate(block, 96, 8, Ordinary);
    }
}

void reuse(PayloadAllocationBackend& backend) {
    auto* first = backend.allocate(3712, 8, Ordinary);
    CHECK(first && !backend.allocate(3712, 8, Ordinary));
    backend.deallocate(first, 3712, 8, Ordinary);
    auto* again = backend.allocate(3712, 8, Ordinary);
    CHECK(again == first);
    backend.deallocate(again, 3712, 8, Ordinary);
}

void isolation(PayloadAllocationBackend& backend) {
    const auto blocks = fillOrdinary(backend);
    auto* first = backend.allocate(96, 8, Lifecycle);
    auto* second = backend.allocate(384, 8, Lifecycle);
    CHECK(first && second && first != second);
    CHECK(std::find(blocks.begin(), blocks.end(), first) == blocks.end());
    CHECK(std::find(blocks.begin(), blocks.end(), second) == blocks.end());
    CHECK(!backend.allocate(1, 8, Lifecycle));
    CHECK(backend.statistics().allocatedBytes == 4864);
    for (auto* block : blocks) {
        backend.deallocate(block, 96, 8, Ordinary);
    }
    CHECK(!backend.allocate(1, 8, Lifecycle));
    backend.deallocate(first, 96, 8, Lifecycle);
    backend.deallocate(second, 384, 8, Lifecycle);
    CHECK(!backend.allocate(385, 8, Lifecycle));
}

void usage(PayloadAllocationBackend& backend) {
    const auto initial = backend.statistics();
    CHECK(initial.peakAllocatedBytes == 0 && initial.allocationAttempts == 0 && initial.allocationFailures == 0);
    auto* small = backend.allocate(24, 8, Ordinary);
    auto* medium = backend.allocate(100, 8, Lifecycle);
    CHECK(small && medium && !backend.allocate(100, 8, Lifecycle));
    backend.deallocate(small, 24, 8, Ordinary);
    const auto stats = backend.statistics();
    CHECK(stats.allocatedBytes == 384 && stats.peakAllocatedBytes == 480);
    CHECK(stats.allocationAttempts == 3 && stats.allocationFailures == 1);
    backend.deallocate(medium, 100, 8, Lifecycle);
    CHECK(backend.statistics().peakAllocatedBytes == 480);
}

void largest(PayloadAllocationBackend& backend) {
    CHECK(backend.statistics().largestAllocatableBlock == 3712);
    auto* large = backend.allocate(3712, 8, Ordinary);
    CHECK(large && backend.statistics().largestAllocatableBlock == 384);
    auto* medium = backend.allocate(384, 8, Ordinary);
    CHECK(medium && backend.statistics().largestAllocatableBlock == 384);
    auto* protectedMedium = backend.allocate(384, 8, Lifecycle);
    CHECK(protectedMedium && backend.statistics().largestAllocatableBlock == 96);
    std::array<void*, 3> small{};
    for (auto& block : small) {
        block = backend.allocate(96, 8, Ordinary);
        CHECK(block);
    }
    auto* protectedSmall = backend.allocate(96, 8, Lifecycle);
    CHECK(protectedSmall && backend.statistics().largestAllocatableBlock == 0);
    backend.deallocate(large, 3712, 8, Ordinary);
    CHECK(backend.statistics().largestAllocatableBlock == 3712);
    backend.deallocate(medium, 384, 8, Ordinary);
    backend.deallocate(protectedMedium, 384, 8, Lifecycle);
    for (auto* block : small) {
        backend.deallocate(block, 96, 8, Ordinary);
    }
    backend.deallocate(protectedSmall, 96, 8, Lifecycle);
}

void concurrent(PayloadAllocationBackend& backend) {
    std::atomic<unsigned> ready{0};
    std::atomic<bool> start{false};
    std::array<std::exception_ptr, 6> failures{};
    std::array<std::thread, 6> workers;
    std::array<unsigned, 6> successes{};
    std::mutex activeMutex;
    std::vector<void*> active;
    for (size_t i = 0; i < workers.size(); ++i) {
        workers[i] = std::thread([&, i] {
            ++ready;
            while (!start) {
                std::this_thread::yield();
            }
            try {
                for (size_t step = 0; step < 400; ++step) {
                    const auto capacity = i % 3 == 0 ? Lifecycle : Ordinary;
                    const size_t size = step % 2 == 0 ? 96 : 384;
                    auto* ptr = backend.allocate(size, 8, capacity);
                    if (!ptr) {
                        std::this_thread::yield();
                        continue;
                    }
                    ++successes[i];
                    {
                        const std::lock_guard<std::mutex> lock(activeMutex);
                        CHECK(std::find(active.begin(), active.end(), ptr) == active.end());
                        active.push_back(ptr);
                    }
                    std::this_thread::yield();
                    {
                        const std::lock_guard<std::mutex> lock(activeMutex);
                        active.erase(std::find(active.begin(), active.end(), ptr));
                    }
                    backend.deallocate(ptr, size, 8, capacity);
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
    unsigned succeeded = 0;
    for (const auto count : successes) {
        succeeded += count;
    }
    const auto stats = backend.statistics();
    CHECK(active.empty() && succeeded > 0);
    CHECK(stats.allocationAttempts == workers.size() * 400);
    CHECK(stats.allocationAttempts - stats.allocationFailures == succeeded);
}

void randomized(PayloadAllocationBackend& backend) {
    struct Allocation {
        unsigned char* bytes;
        size_t size;
        size_t alignment;
        Capacity capacity;
        unsigned char marker;
    };
    std::vector<Allocation> live;
    std::mt19937 rng(0x46500901);
    const std::array<size_t, 6> sizes{1, 96, 97, 384, 385, 3712};
    const auto release = [&backend](const Allocation& entry) {
        CHECK(std::all_of(entry.bytes, entry.bytes + entry.size,
                          [&](unsigned char value) { return value == entry.marker; }));
        backend.deallocate(entry.bytes, entry.size, entry.alignment, entry.capacity);
    };
    for (unsigned step = 0; step < 3000; ++step) {
        if (!live.empty() && rng() % 3 == 0) {
            const auto index = rng() % live.size();
            release(live[index]);
            live.erase(live.begin() + index);
            continue;
        }
        const auto size = sizes[rng() % sizes.size()];
        const size_t alignment = 1u << (rng() % 4);
        const auto capacity = rng() % 4 == 0 ? Lifecycle : Ordinary;
        auto* bytes = static_cast<unsigned char*>(backend.allocate(size, alignment, capacity));
        if (bytes) {
            CHECK(reinterpret_cast<uintptr_t>(bytes) % alignment == 0);
            CHECK(std::none_of(live.begin(), live.end(),
                               [&](const Allocation& entry) { return entry.bytes == bytes; }));
            const auto marker = static_cast<unsigned char>(step);
            std::fill_n(bytes, size, marker);
            live.push_back({bytes, size, alignment, capacity, marker});
        }
    }
    for (const auto& entry : live) {
        release(entry);
    }
    recovered(backend);
    isolation(backend);
}
} // namespace

int main() {
    const struct { const char* id; void (*run)(PayloadAllocationBackend&); } tests[] = {
        {"FP-01", smallest}, {"FP-02", boundaries}, {"FP-03", exhaustion},
        {"FP-04", reuse}, {"FP-05", isolation}, {"FP-06", usage},
        {"FP-07", largest}, {"FP-08", concurrent}, {"FP-09", randomized}
    };
    bool failed = false;
    for (const auto& test : tests) {
        try {
            FixedPoolBackend backend;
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
