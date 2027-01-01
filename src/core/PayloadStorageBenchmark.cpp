#include "PayloadStorageBenchmark.h"

#if defined(MATRIX_PAYLOAD_STORAGE_BENCHMARK) && MATRIX_PAYLOAD_STORAGE_BENCHMARK == 1
#include "ArenaBackend.h"
#include "ManagedHeapBackend.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <random>

namespace {
using Manager = PayloadManager;
using Result = Manager::Result;
using Capacity = PayloadCapacity;
using Backend = PayloadAllocationBackend;
constexpr auto Ordinary = Capacity::Ordinary;
constexpr auto Lifecycle = Capacity::Lifecycle;
constexpr Manager::Owner Owner = 1;
constexpr uint32_t HeapCaps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
constexpr size_t SaturationAttempts = Manager::DescriptorCapacity + 8;
constexpr size_t SlotCount = SaturationAttempts > 96 ? SaturationAttempts + 2 : 98;
static_assert(MATRIX_PAYLOAD_SMALL_FAST_PATH == 0, "ESP32 payload comparison uses backend storage only");

constexpr size_t Small[] = {8, 16, 24, 32, 48, 64};
constexpr size_t Mixed[] = {8, 16, 24, 32, 48, 64, 80, 96, 128, 192, 256, 384};
constexpr size_t Large[] = {3680, 3712, 3840, 3912};
constexpr size_t Fragments[] = {96, 128, 192, 256};
constexpr size_t RandomSizes[] = {
    8, 16, 24, 32, 48, 64, 80, 96, 128, 192, 256, 384, 3680, 3712, 3840, 3912
};

struct Heap {
    size_t free;
    size_t largest;
};

Heap readHeap() {
    return {heap_caps_get_free_size(HeapCaps), heap_caps_get_largest_free_block(HeapCaps)};
}

template<class... Args>
void printLine(const char* format, Args... args) {
    char line[256];
    std::snprintf(line, sizeof(line), format, args...);
    Serial.println(line);
}

// Exact 1-us buckets below 32 us, four buckets per doubling to 2047 us,
// and a single overflow bucket. Percentiles report bucket upper bounds.
class Timing {
public:
    void add(uint32_t us) {
        size_t bucket = us;
        if (us >= 2048) {
            bucket = 56;
        } else if (us >= 32) {
            uint32_t base = 32;
            bucket = 32;
            while (us >= base * 2) {
                base *= 2;
                bucket += 4;
            }
            bucket += (us - base) / (base / 4);
        }
        ++counts_[bucket];
        ++total_;
        maximum_ = std::max(maximum_, us);
    }

    unsigned percentile(unsigned percent) const {
        const auto rank = (total_ * percent + 99) / 100;
        unsigned seen = 0;
        for (size_t i = 0; rank != 0 && i < 56; ++i) {
            seen += counts_[i];
            if (seen >= rank) {
                if (i < 32) {
                    return i;
                }
                const auto width = 8u << ((i - 32) / 4);
                const auto upper = static_cast<uint32_t>(width * (5u + (i - 32) % 4) - 1);
                return std::min(maximum_, upper);
            }
        }
        return maximum_;
    }

    unsigned maximum() const { return maximum_; }

private:
    uint16_t counts_[57]{};
    unsigned total_ = 0;
    uint32_t maximum_ = 0;
};

unsigned char pattern(uint32_t serial, size_t index) {
    return static_cast<unsigned char>((serial >> (8 * (index % 4))) ^ (0xA5u + index));
}

template<size_t Size>
struct alignas(8) Payload {
    explicit Payload(uint32_t serial) noexcept {
        for (size_t i = 0; i < Size; ++i) {
            bytes[i] = pattern(serial, i);
        }
    }
    unsigned char bytes[Size];
};

template<size_t Size>
bool intact(Manager& manager, Manager::Handle handle, uint32_t serial) {
    Manager::ReadLease<Payload<Size>> lease;
    if (manager.read(handle, lease) != Result::Ok) {
        return false;
    }
    for (size_t i = 0; i < Size; ++i) {
        if (lease->bytes[i] != pattern(serial, i)) {
            return false;
        }
    }
    return true;
}

class Run {
public:
    explicit Run(Backend& backend)
        : backend_(backend), manager_(backend), initial_(backend.statistics()),
          last_(initial_), minBlock_(initial_.largestAllocatableBlock),
          heapStart_(readHeap()), heapLast_(heapStart_), minHeap_(heapStart_.free) {}

    bool put(size_t index, size_t size, Capacity capacity = Ordinary) {
        switch (size) {
            case 8: return reserve<8>(index, capacity);
            case 16: return reserve<16>(index, capacity);
            case 24: return reserve<24>(index, capacity);
            case 32: return reserve<32>(index, capacity);
            case 48: return reserve<48>(index, capacity);
            case 64: return reserve<64>(index, capacity);
            case 80: return reserve<80>(index, capacity);
            case 96: return reserve<96>(index, capacity);
            case 128: return reserve<128>(index, capacity);
            case 192: return reserve<192>(index, capacity);
            case 256: return reserve<256>(index, capacity);
            case 384: return reserve<384>(index, capacity);
            case 3680: return reserve<3680>(index, capacity);
            case 3712: return reserve<3712>(index, capacity);
            case 3840: return reserve<3840>(index, capacity);
            case 3912: return reserve<3912>(index, capacity);
        }
        require(false, "unsupported size");
        return false;
    }

    void verify(size_t index) {
        const auto& slot = slots_[index];
        if (slot.handle) {
            require(slot.verify(manager_, slot.handle, slot.serial), "payload integrity");
        }
    }

    void drop(size_t index) {
        auto& slot = slots_[index];
        if (!slot.handle) {
            return;
        }
        verify(index);
        const auto start = esp_timer_get_time();
        const auto result = manager_.release(slot.handle, Owner);
        const auto end = esp_timer_get_time();
        release_.add(static_cast<uint32_t>(end - start));
        if (require(result == Result::Ok, "release failed")) {
            liveBytes_ -= slot.size;
            slot = Slot{};
        }
        sample();
    }

    void drain() {
        for (size_t i = 0; i < slots_.size(); ++i) {
            drop(i);
        }
        const auto diagnostics = manager_.diagnostics();
        require(!diagnostics.inUse && !diagnostics.lifecycleInUse && !diagnostics.backendStorage.inUse &&
                !liveBytes_ && !last_.allocatedBytes, "live descriptors or bytes after drain");
        require(last_.largestAllocatableBlock == initial_.largestAllocatableBlock, "largest block did not recover");
        require(attempts_ == successes_ + descriptorRejections_ + backendRejections_ &&
                successes_ == diagnostics.backendStorage.allocations &&
                last_.allocationAttempts == successes_ + backendRejections_ &&
                last_.allocationFailures == backendRejections_, "allocation accounting");
    }

    bool require(bool condition, const char* error) {
        if (!condition && !error_) {
            error_ = error;
        }
        return condition;
    }

    bool passed() const { return error_ == nullptr; }

    void report(const char* backend, const char* workload) const {
        printLine("[PAYLOAD-BENCH] %s %s %s attempts=%u ok=%u descriptor_reject=%u backend_reject=%u"
                  " lifecycle=%u/%u peak_requested=%u peak_occupied=%u block=%u/%u/%u",
                      backend, workload, passed() ? "PASS" : "FAIL",
                      attempts_, successes_, descriptorRejections_, backendRejections_,
                      lifecycleSuccesses_, lifecycleAttempts_, unsigned(peakRequested_),
                      unsigned(last_.peakAllocatedBytes), unsigned(initial_.largestAllocatableBlock),
                      unsigned(minBlock_), unsigned(last_.largestAllocatableBlock));
        printLine("[PAYLOAD-BENCH] %s %s heap_free=%u/%u/%u heap_largest=%u/%u"
                  " reserve_us=%u/%u/%u/%u release_us=%u/%u/%u/%u",
                      backend, workload, unsigned(heapStart_.free), unsigned(minHeap_), unsigned(heapLast_.free),
                      unsigned(heapStart_.largest), unsigned(heapLast_.largest),
                      reserve_.percentile(50), reserve_.percentile(95), reserve_.percentile(99), reserve_.maximum(),
                      release_.percentile(50), release_.percentile(95), release_.percentile(99), release_.maximum());
        if (error_) {
            printLine("[PAYLOAD-BENCH] %s %s error=%s", backend, workload, error_);
        }
    }

private:
    struct Slot {
        Manager::Handle handle;
        uint32_t serial = 0;
        size_t size = 0;
        bool (*verify)(Manager&, Manager::Handle, uint32_t) = nullptr;
    };

    template<size_t Size>
    bool reserve(size_t index, Capacity capacity) {
        static_assert(sizeof(Payload<Size>) == Size, "benchmark payload size changed");
        auto& slot = slots_[index];
        if (!require(!slot.handle, "destination slot still live")) {
            return false;
        }
        ++attempts_;
        lifecycleAttempts_ += capacity == Lifecycle;
        const auto start = esp_timer_get_time();
        const auto result = manager_.reserve<Payload<Size>>(Owner, capacity, false, slot.handle);
        const auto end = esp_timer_get_time();
        reserve_.add(static_cast<uint32_t>(end - start));
        if (result != Result::Ok) {
            if (result == Result::DescriptorsExhausted) {
                ++descriptorRejections_;
                const auto stats = manager_.diagnostics();
                require(capacity == Lifecycle ? stats.lifecycleInUse == Manager::LifecycleCapacity :
                        stats.inUse - stats.lifecycleInUse == Manager::DescriptorCapacity - Manager::LifecycleCapacity,
                        "descriptor rejection without saturation");
            } else if (result == Result::AllocationFailed) {
                ++backendRejections_;
            } else {
                require(false, "unexpected reserve result");
            }
            require(!slot.handle, "failed reservation returned handle");
            const auto previous = last_.allocatedBytes;
            sample();
            require(last_.allocatedBytes == previous, "failed reservation leaked storage");
            return false;
        }
        ++successes_;
        lifecycleSuccesses_ += capacity == Lifecycle;
        if (!require(manager_.construct<Payload<Size>>(slot.handle, Owner, attempts_) == Result::Ok &&
                     manager_.publish(slot.handle, Owner) == Result::Ok, "construction or publication failed")) {
            manager_.rollback(slot.handle, Owner);
            slot = Slot{};
            sample();
            return false;
        }
        slot.serial = attempts_;
        slot.size = Size;
        slot.verify = intact<Size>;
        liveBytes_ += Size;
        peakRequested_ = std::max(peakRequested_, liveBytes_);
        sample();
        require(last_.allocatedBytes >= liveBytes_, "backend charge below live payload bytes");
        return true;
    }

    void sample() {
        last_ = backend_.statistics();
        minBlock_ = std::min(minBlock_, last_.largestAllocatableBlock);
        heapLast_ = readHeap();
        minHeap_ = std::min(minHeap_, heapLast_.free);
        if (++samples_ % 32 == 0) {
            delay(1);
        }
    }

    Backend& backend_;
    Manager manager_;
    std::array<Slot, SlotCount> slots_{};
    Backend::Statistics initial_, last_;
    size_t minBlock_;
    Heap heapStart_, heapLast_;
    size_t minHeap_;
    Timing reserve_, release_;
    const char* error_ = nullptr;
    size_t liveBytes_ = 0, peakRequested_ = 0;
    unsigned attempts_ = 0, successes_ = 0, descriptorRejections_ = 0, backendRejections_ = 0;
    unsigned lifecycleAttempts_ = 0, lifecycleSuccesses_ = 0, samples_ = 0;
};

template<size_t Count>
void sequential(Run& run, const size_t (&sizes)[Count], size_t iterations) {
    for (size_t i = 0; i < iterations; ++i) {
        run.put(0, sizes[i % Count]);
        run.drop(0);
    }
}

void retained(Run& run) {
    for (size_t i = 0; i < 100; ++i) {
        const auto slot = i % 12;
        run.drop(slot);
        run.put(slot, Mixed[(i + i / 12) % 12]);
        run.verify((slot + 5) % 12);
    }
}

void fragmentation(Run& run) {
    for (size_t cycle = 0; cycle < 100; ++cycle) {
        for (size_t slot = 0; slot < 12; ++slot) {
            run.put(slot, Fragments[(cycle + slot) % 4]);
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
    for (size_t cycle = 0; cycle < 10; ++cycle) {
        bool rejected = false;
        for (size_t slot = 0; slot < SaturationAttempts; ++slot) {
            const bool accepted = run.put(slot, lifecycle ? 8 : Small[(slot + cycle) % 6]);
            rejected = rejected || !accepted;
        }
        run.require(rejected, "ordinary saturation not reached");
        if (lifecycle) {
            const bool first = run.put(SaturationAttempts, 96, Lifecycle);
            const bool second = run.put(SaturationAttempts + 1, 384, Lifecycle);
            run.require(first && second, "protected lifecycle reservation rejected");
        }
        run.drain();
    }
}

void randomized(Run& run) {
    static std::mt19937 rng;
    rng.seed(0x50420701);
    for (size_t i = 0; i < 10000; ++i) {
        const auto slot = rng() % 96;
        const auto action = rng() % 20;
        const auto size = RandomSizes[rng() % 16];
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
    for (size_t i = 0; i < 100; ++i) {
        run.put(0, Large[i % 4]);
        run.put(1, Small[i % 6]);
        run.drop(1);
        run.drop(0);
    }
}

// Placement storage keeps the allocator, manager, and samples off the Arduino
// loop stack. Only one backend object is constructed in backendStorage at a time.
using BackendStorage = std::aligned_union<0, ArenaBackend, ManagedHeapBackend>::type;
BackendStorage backendStorage;
alignas(Run) unsigned char runStorage[sizeof(Run)];

template<class Allocator>
bool benchmark(const char* name) {
    const struct { const char* id; void (*run)(Run&); } workloads[] = {
        {"PB-01", [](Run& run) { sequential(run, Small, 1000); }},
        {"PB-02", [](Run& run) { sequential(run, Mixed, 1000); }},
        {"PB-03", [](Run& run) { sequential(run, Large, 100); }},
        {"PB-04", retained}, {"PB-05", fragmentation},
        {"PB-06", [](Run& run) { saturation(run, false); }},
        {"PB-07", randomized}, {"PB-08", alternating},
        {"PB-09", [](Run& run) { saturation(run, true); }}
    };
    bool passed = true;
    for (const auto& workload : workloads) {
        const auto before = readHeap();
        auto* backend = ::new (&backendStorage) Allocator;
        auto* run = ::new (runStorage) Run(*backend);
        workload.run(*run);
        run->drain();
        passed = run->passed() && passed;
        run->report(name, workload.id);
        run->~Run();
        backend->~Allocator();
        const auto after = readHeap();
        printLine("[PAYLOAD-BENCH] %s %s heap_before_free/largest=%u/%u heap_after_free/largest=%u/%u",
                      name, workload.id, unsigned(before.free), unsigned(before.largest),
                      unsigned(after.free), unsigned(after.largest));
        delay(1);
    }
    return passed;
}

bool pressureCheck() {
    struct Chunk { Chunk* next; };
    constexpr size_t Threshold = MATRIX_PAYLOAD_HEAP_MIN_FREE;
    constexpr size_t SafetyFloor = Threshold < 8192 ? 8192 : Threshold;
    constexpr size_t Target = SafetyFloor + 512;
    constexpr size_t ProbeSize = 3680;
    auto* backend = ::new (&backendStorage) ManagedHeapBackend;
    const auto initial = backend->statistics();
    const auto before = readHeap();
    Chunk* held = nullptr;
    size_t chunks = 0;
    size_t free = before.free;
    size_t minFree = free;
    // Leave headroom for allocator overhead and never request bytes that
    // consume the safety floor. Keep the chain in the pressure allocations.
    while (free > Target + 256 && chunks < 512) {
        size_t bytes = std::min(size_t{4096}, free - Target - 128);
        void* storage = nullptr;
        while (bytes >= 64 && !storage) {
            storage = heap_caps_malloc(bytes, HeapCaps);
            bytes /= 2;
        }
        if (!storage) {
            break;
        }
        held = ::new (storage) Chunk{held};
        ++chunks;
        if (chunks % 8 == 0) {
            delay(1);
        }
        free = heap_caps_get_free_size(HeapCaps);
        minFree = std::min(minFree, free);
        if (free < SafetyFloor) {
            break;
        }
    }
    const auto pressured = readHeap();
    const bool nearThreshold = chunks > 0 && minFree >= SafetyFloor &&
                               pressured.free <= Target + 256 &&
                               pressured.free >= Threshold && pressured.free - Threshold < ProbeSize;
    void* ordinary = nullptr;
    void* small = nullptr;
    void* large = nullptr;
    bool rejected = false;
    if (nearThreshold) {
        ordinary = backend->allocate(ProbeSize, 8, Ordinary);
        const auto during = backend->statistics();
        rejected = !ordinary && during.allocatedBytes == 0 &&
                   during.allocationFailures == initial.allocationFailures + 1;
        small = backend->allocate(96, 8, Lifecycle);
        large = backend->allocate(384, 8, Lifecycle);
    }
    const bool lifecycle = small && large;
    backend->deallocate(ordinary, ProbeSize, 8, Ordinary);
    backend->deallocate(small, 96, 8, Lifecycle);
    backend->deallocate(large, 384, 8, Lifecycle);
    for (size_t freed = 0; held; ++freed) {
        auto* chunk = held;
        held = chunk->next;
        heap_caps_free(chunk);
        if (freed % 8 == 7) {
            delay(1);
        }
    }
    auto* retry = backend->allocate(ProbeSize, 8, Ordinary);
    const bool reused = retry != nullptr;
    backend->deallocate(retry, ProbeSize, 8, Ordinary);
    const auto final = backend->statistics();
    backend->~ManagedHeapBackend();
    const auto after = readHeap();
    const bool recovered = final.allocatedBytes == 0 &&
                           final.largestAllocatableBlock == initial.largestAllocatableBlock &&
                           after.free >= before.free;
    const bool passed = nearThreshold && rejected && lifecycle && reused && recovered;
    printLine("[PAYLOAD-BENCH] managed_heap pressure %s threshold=%u free_before/min/pressured/after=%u/%u/%u/%u"
              " chunks=%u reached=%u rejected=%u lifecycle=%u retry=%u recovered=%u",
                  passed ? "PASS" : "FAIL", unsigned(Threshold), unsigned(before.free), unsigned(minFree),
                  unsigned(pressured.free), unsigned(after.free), unsigned(chunks), unsigned(nearThreshold),
                  unsigned(rejected), unsigned(lifecycle), unsigned(reused), unsigned(recovered));
    return passed;
}
} // namespace

void runPayloadStorageBenchmark() {
    printLine("[PAYLOAD-BENCH] START inline=0 arena_size=%u managed_heap_size=%u backend_workspace=%u run_workspace=%u",
                  unsigned(sizeof(ArenaBackend)), unsigned(sizeof(ManagedHeapBackend)),
                  unsigned(sizeof(backendStorage)), unsigned(sizeof(runStorage)));
    Serial.println("[PAYLOAD-BENCH] block=before/min/after heap_free=before/min/after heap_largest=before/after");
    Serial.println("[PAYLOAD-BENCH] us=median/p95/p99/max; percentiles use bucket upper bounds, overflow uses max");
    const bool arena = benchmark<ArenaBackend>("arena");
    const bool heap = benchmark<ManagedHeapBackend>("managed_heap");
    const bool pressure = pressureCheck();
    printLine("[PAYLOAD-BENCH] FINAL %s", arena && heap && pressure ? "PASS" : "FAIL");
    Serial.flush();
}
#endif
