#include "src/core/ArenaBackend.h"
#include "src/core/FixedPoolBackend.h"
#include "src/core/ManagedHeapBackend.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <exception>
#include <iomanip>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Manager = PayloadManager;
using Result = Manager::Result;
using Capacity = PayloadCapacity;
using Clock = std::chrono::steady_clock;
constexpr Manager::Owner Owner = 1;
constexpr auto Ordinary = Capacity::Ordinary;
constexpr auto Lifecycle = Capacity::Lifecycle;
constexpr size_t SaturationAttempts = Manager::DescriptorCapacity + 8;
constexpr size_t SlotCount = SaturationAttempts > 96 ? SaturationAttempts + 2 : 98;
constexpr size_t InlineCapacity = MATRIX_PAYLOAD_INLINE_CAPACITY;
constexpr bool InlineEnabled = MATRIX_PAYLOAD_SMALL_FAST_PATH != 0;

#define CHECK(condition) do { if (!(condition)) { \
    throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #condition); \
} } while (false)

constexpr std::array<size_t, 6> Small{8, 16, 24, 32, 48, 64};
constexpr std::array<size_t, 12> Mixed{8, 16, 24, 32, 48, 64, 80, 96, 128, 192, 256, 384};
constexpr std::array<size_t, 4> Large{3680, 3712, 3840, 3912};
constexpr std::array<size_t, 4> Fragments{96, 128, 192, 256};
constexpr std::array<size_t, 16> RandomSizes{
    8, 16, 24, 32, 48, 64, 80, 96, 128, 192, 256, 384, 3680, 3712, 3840, 3912
};

unsigned char pattern(uint64_t serial, size_t offset) {
    return static_cast<unsigned char>((serial >> ((offset % 8) * 8)) ^ (0xA5u + offset));
}

template<size_t Size>
struct alignas(8) Payload {
    explicit Payload(uint64_t serial) noexcept {
        for (size_t i = 0; i < Size; ++i) {
            bytes[i] = pattern(serial, i);
        }
    }
    unsigned char bytes[Size];
};

struct Slot {
    Manager::Handle handle;
    size_t bytes = 0;
    uint64_t serial = 0;
    void (*verify)(Manager&, const Slot&) = nullptr;
};

template<size_t Size>
void verifyPayload(Manager& manager, const Slot& slot) {
    Manager::ReadLease<Payload<Size>> lease;
    CHECK(manager.read(slot.handle, lease) == Result::Ok);
    for (size_t i = 0; i < Size; ++i) {
        CHECK(lease->bytes[i] == pattern(slot.serial, i));
    }
}

uint64_t elapsed(Clock::time_point start, Clock::time_point end) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(end - start).count();
}

void printLatency(const char* key, std::vector<uint64_t>& samples) {
    std::sort(samples.begin(), samples.end());
    const auto percentile = [&samples](size_t percent) -> uint64_t {
        return samples.empty() ? 0 : samples[(samples.size() * percent + 99) / 100 - 1];
    };
    std::cout << ",\"" << key << "\":{\"samples\":" << samples.size()
              << ",\"median\":" << percentile(50) << ",\"p95\":" << percentile(95)
              << ",\"p99\":" << percentile(99) << ",\"max\":" << percentile(100) << '}';
}

class Run {
public:
    explicit Run(PayloadAllocationBackend& backend)
        : backend_(backend), manager_(backend), before_(backend.statistics()),
          last_(before_), minLargest_(before_.largestAllocatableBlock) {
        allocationTimes_.reserve(100000);
        reclamationTimes_.reserve(100000);
    }

    bool put(size_t index, size_t size, Capacity capacity = Ordinary) {
        switch (size) {
            case 8: return allocate<8>(index, capacity);
            case 16: return allocate<16>(index, capacity);
            case 24: return allocate<24>(index, capacity);
            case 32: return allocate<32>(index, capacity);
            case 48: return allocate<48>(index, capacity);
            case 64: return allocate<64>(index, capacity);
            case 80: return allocate<80>(index, capacity);
            case 96: return allocate<96>(index, capacity);
            case 128: return allocate<128>(index, capacity);
            case 192: return allocate<192>(index, capacity);
            case 256: return allocate<256>(index, capacity);
            case 384: return allocate<384>(index, capacity);
            case 3680: return allocate<3680>(index, capacity);
            case 3712: return allocate<3712>(index, capacity);
            case 3840: return allocate<3840>(index, capacity);
            case 3912: return allocate<3912>(index, capacity);
        }
        throw std::runtime_error("unsupported benchmark size");
    }

    void verify(size_t index) {
        const auto& slot = slots_[index];
        if (slot.verify) {
            slot.verify(manager_, slot);
        }
    }

    void drop(size_t index) {
        auto& slot = slots_[index];
        if (!slot.handle) {
            return;
        }
        verify(index);
        const auto start = Clock::now();
        const auto result = manager_.release(slot.handle, Owner);
        const auto end = Clock::now();
        reclamationTimes_.push_back(elapsed(start, end));
        CHECK(result == Result::Ok);
        liveRequested_ -= slot.bytes;
        slot = Slot{};
        sample();
    }

    void drain() {
        for (size_t i = 0; i < slots_.size(); ++i) {
            drop(i);
        }
        const auto stats = manager_.diagnostics();
        CHECK(liveRequested_ == 0 && last_.allocatedBytes == 0);
        CHECK(stats.inUse == 0 && stats.lifecycleInUse == 0);
        CHECK(stats.inlineStorage.inUse == 0 && stats.backendStorage.inUse == 0);
        CHECK(last_.largestAllocatableBlock == before_.largestAllocatableBlock);
        CHECK(attempts_ == successes_ + descriptorRejections_ + backendRejections_);
        CHECK(successes_ == stats.inlineStorage.allocations + stats.backendStorage.allocations);
        CHECK(last_.allocationAttempts == stats.backendStorage.allocations + backendRejections_);
        CHECK(last_.allocationFailures == backendRejections_);
        CHECK(reclamationTimes_.size() == successes_);
    }

    void report(const char* backend, const char* workload) {
        const auto stats = manager_.diagnostics();
        std::cout << "{\"backend\":" << std::quoted(backend)
                  << ",\"workload\":" << std::quoted(workload)
                  << ",\"attempts\":" << attempts_ << ",\"successes\":" << successes_
                  << ",\"rejections\":" << attempts_ - successes_
                  << ",\"descriptor_rejections\":" << descriptorRejections_
                  << ",\"backend_rejections\":" << backendRejections_
                  << ",\"backend_attempts\":" << last_.allocationAttempts
                  << ",\"lifecycle_attempts\":" << lifecycleAttempts_
                  << ",\"lifecycle_successes\":" << lifecycleSuccesses_
                  << ",\"inline_successes\":" << stats.inlineStorage.allocations
                  << ",\"backend_successes\":" << stats.backendStorage.allocations
                  << ",\"requested_bytes_attempted\":" << requested_
                  << ",\"requested_bytes_accepted\":" << accepted_
                  << ",\"occupied_bytes_admitted\":" << occupied_
                  << ",\"peak_live_payload_bytes\":" << peakRequested_
                  << ",\"peak_backend_allocated_bytes\":" << last_.peakAllocatedBytes
                  << ",\"peak_occupied_bytes\":" << peakOccupied_
                  << ",\"largest_before\":" << before_.largestAllocatableBlock
                  << ",\"largest_during_min\":" << minLargest_
                  << ",\"largest_after\":" << last_.largestAllocatableBlock
                  << ",\"recovered\":true";
        printLatency("allocation_ns", allocationTimes_);
        printLatency("reclamation_ns", reclamationTimes_);
        std::cout << "}\n";
    }

private:
    template<size_t Size>
    bool allocate(size_t index, Capacity capacity) {
        static_assert(sizeof(Payload<Size>) == Size, "benchmark requests must retain their exact size");
        auto& slot = slots_[index];
        CHECK(!slot.handle);
        ++attempts_;
        requested_ += Size;
        if (capacity == Lifecycle) {
            ++lifecycleAttempts_;
        }
        const auto previousBackendBytes = last_.allocatedBytes;
        const auto start = Clock::now();
        const auto result = manager_.reserve<Payload<Size>>(Owner, capacity, false, slot.handle);
        const auto end = Clock::now();
        allocationTimes_.push_back(elapsed(start, end));
        constexpr bool fitsInline = InlineEnabled && Size <= InlineCapacity;
        if (result != Result::Ok) {
            CHECK(!slot.handle);
            if (result == Result::DescriptorsExhausted) {
                const auto stats = manager_.diagnostics();
                if (capacity == Lifecycle) {
                    CHECK(stats.lifecycleInUse == Manager::LifecycleCapacity);
                } else {
                    CHECK(stats.inUse - stats.lifecycleInUse ==
                          Manager::DescriptorCapacity - Manager::LifecycleCapacity);
                }
                ++descriptorRejections_;
            } else {
                CHECK(result == Result::AllocationFailed && !fitsInline);
                ++backendRejections_;
            }
            sample();
            CHECK(last_.allocatedBytes == previousBackendBytes);
            return false;
        }

        slot.bytes = Size;
        slot.serial = attempts_;
        slot.verify = verifyPayload<Size>;
        CHECK(manager_.construct<Payload<Size>>(slot.handle, Owner, slot.serial) == Result::Ok);
        CHECK(manager_.publish(slot.handle, Owner) == Result::Ok);
        ++successes_;
        if (capacity == Lifecycle) {
            ++lifecycleSuccesses_;
        }
        accepted_ += Size;
        liveRequested_ += Size;
        sample();
        CHECK(last_.allocatedBytes >= previousBackendBytes);
        const auto backendCharge = last_.allocatedBytes - previousBackendBytes;
        CHECK(fitsInline ? backendCharge == 0 : backendCharge >= Size);
        occupied_ += fitsInline ? chargeInline() : backendCharge;
        return true;
    }

    static constexpr size_t chargeInline() {
        return (InlineCapacity + 7) / 8 * 8;
    }

    void sample() {
        last_ = backend_.statistics();
        minLargest_ = std::min(minLargest_, last_.largestAllocatableBlock);
        peakRequested_ = std::max(peakRequested_, liveRequested_);
        const auto inlineBytes = manager_.diagnostics().inlineStorage.inUse * chargeInline();
        peakOccupied_ = std::max(peakOccupied_, inlineBytes + last_.allocatedBytes);
    }

    PayloadAllocationBackend& backend_;
    Manager manager_;
    std::array<Slot, SlotCount> slots_{};
    PayloadAllocationBackend::Statistics before_, last_;
    size_t minLargest_;
    size_t liveRequested_ = 0, peakRequested_ = 0, peakOccupied_ = 0;
    uint64_t attempts_ = 0, successes_ = 0, descriptorRejections_ = 0, backendRejections_ = 0;
    uint64_t lifecycleAttempts_ = 0, lifecycleSuccesses_ = 0;
    uint64_t requested_ = 0, accepted_ = 0, occupied_ = 0;
    std::vector<uint64_t> allocationTimes_, reclamationTimes_;
};

template<size_t Count>
void sequential(Run& run, const std::array<size_t, Count>& sizes, size_t iterations) {
    for (size_t i = 0; i < iterations; ++i) {
        run.put(0, sizes[i % sizes.size()]);
        run.drop(0);
    }
}

void small(Run& run) { sequential(run, Small, 10000); }
void mixed(Run& run) { sequential(run, Mixed, 10000); }
void large(Run& run) { sequential(run, Large, 1000); }

void retained(Run& run) {
    for (size_t i = 0; i < 1000; ++i) {
        const auto slot = i % 12;
        run.drop(slot);
        run.put(slot, Mixed[(i + i / 12) % Mixed.size()]);
        run.verify((slot + 5) % 12);
    }
}

void fragmentation(Run& run) {
    for (size_t i = 0; i < 1000; ++i) {
        for (size_t slot = 0; slot < 12; ++slot) {
            run.put(slot, Fragments[(i + slot) % Fragments.size()]);
        }
        for (size_t slot = 0; slot < 12; slot += 2) {
            run.drop(slot);
        }
        run.put(0, 384);
        run.put(2, 256);
        run.put(4, 3712);
        run.drain();
    }
}

void saturation(Run& run, bool lifecycle) {
    for (size_t cycle = 0; cycle < 100; ++cycle) {
        bool saturated = false;
        for (size_t slot = 0; slot < SaturationAttempts; ++slot) {
            const bool accepted = run.put(slot, lifecycle ? 8 : Small[(slot + cycle) % Small.size()]);
            saturated = saturated || !accepted;
        }
        CHECK(saturated);
        if (lifecycle) {
            CHECK(run.put(SaturationAttempts, 96, Lifecycle));
            CHECK(run.put(SaturationAttempts + 1, 384, Lifecycle));
        }
        run.drain();
    }
}

void randomized(Run& run) {
    std::mt19937 rng(0x50420701);
    for (size_t i = 0; i < 100000; ++i) {
        const auto slot = rng() % 96;
        const auto action = rng() % 20;
        const auto size = RandomSizes[rng() % RandomSizes.size()];
        if (action < 11) {
            run.drop(slot);
            run.put(slot, size);
        } else if (action < 17) {
            run.drop(slot);
        } else {
            run.verify(slot);
        }
    }
}

void alternating(Run& run) {
    for (size_t i = 0; i < 1000; ++i) {
        run.put(0, Large[i % Large.size()]);
        run.put(1, Small[i % Small.size()]);
        run.drop(1);
        run.drop(0);
    }
}

template<class Backend>
bool benchmark(const char* name) {
    const struct { const char* id; void (*run)(Run&); } workloads[] = {
        {"PB-01", small}, {"PB-02", mixed}, {"PB-03", large}, {"PB-04", retained},
        {"PB-05", fragmentation}, {"PB-06", [](Run& run) { saturation(run, false); }},
        {"PB-07", randomized}, {"PB-08", alternating},
        {"PB-09", [](Run& run) { saturation(run, true); }}
    };
    bool passed = true;
    for (const auto& workload : workloads) {
        try {
            Backend backend;
            Run run(backend);
            workload.run(run);
            run.drain();
            run.report(name, workload.id);
        } catch (const std::exception& error) {
            passed = false;
            std::cout << "{\"backend\":" << std::quoted(name)
                      << ",\"workload\":" << std::quoted(workload.id)
                      << ",\"recovered\":false,\"correctness_error\":" << std::quoted(error.what()) << "}\n";
        }
    }
    return passed;
}
} // namespace

int main() {
    const bool fixed = benchmark<FixedPoolBackend>("fixed_pool");
    const bool arena = benchmark<ArenaBackend>("arena");
    const bool heap = benchmark<ManagedHeapBackend>("managed_heap");
    return fixed && arena && heap ? 0 : 1;
}
