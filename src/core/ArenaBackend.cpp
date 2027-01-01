#include "ArenaBackend.h"

#include <algorithm>
#include <limits>

ArenaBackend::ArenaBackend() noexcept {
    setMark(0, Mark::FreeStart);
    setMark(OrdinaryEnd, Mark::FreeStart);
}

ArenaBackend::Region ArenaBackend::region(PayloadCapacity capacity) noexcept {
    switch (capacity) {
        case PayloadCapacity::Ordinary: return {0, OrdinaryEnd};
        case PayloadCapacity::Lifecycle: return {OrdinaryEnd, QuantumCount};
    }
    return {0, 0};
}

bool ArenaBackend::validRequest(size_t size, size_t alignment, Region region) noexcept {
    return size != 0 && size <= (region.end - region.begin) * Quantum &&
           alignment != 0 && (alignment & (alignment - 1)) == 0;
}

ArenaBackend::Mark ArenaBackend::mark(size_t quantum) const noexcept {
    const size_t shift = (quantum % 4) * 2;
    return static_cast<Mark>((marks_[quantum / 4] >> shift) & 3u);
}

void ArenaBackend::setMark(size_t quantum, Mark value) noexcept {
    const size_t shift = (quantum % 4) * 2;
    auto& byte = marks_[quantum / 4];
    byte = static_cast<uint8_t>((byte & ~(3u << shift)) |
                                (static_cast<unsigned>(value) << shift));
}

size_t ArenaBackend::blockEnd(size_t begin, size_t limit) const noexcept {
    size_t end = begin + 1;
    while (end < limit && mark(end) == Mark::Interior) {
        ++end;
    }
    return end;
}

void* ArenaBackend::allocate(size_t size, size_t alignment, PayloadCapacity capacity) noexcept {
    const Region range = region(capacity);
    const std::lock_guard<Mutex> lock(mutex_);
    if (allocationAttempts_ != std::numeric_limits<uint32_t>::max()) {
        ++allocationAttempts_;
    }

    if (validRequest(size, alignment, range)) {
        const size_t needed = size / Quantum + (size % Quantum != 0);
        const size_t effectiveAlignment = alignment < Quantum ? Quantum : alignment;
        for (size_t begin = range.begin; begin < range.end;) {
            const size_t end = blockEnd(begin, range.end);
            if (mark(begin) == Mark::FreeStart && needed <= end - begin) {
                const auto address = reinterpret_cast<uintptr_t>(storage_ + begin * Quantum);
                const size_t mask = effectiveAlignment - 1;
                const size_t leading = ((effectiveAlignment - (address & mask)) & mask) / Quantum;
                if (leading <= end - begin - needed) {
                    const size_t start = begin + leading;
                    const size_t tail = start + needed;
                    setMark(start, Mark::UsedStart);
                    if (tail < end) {
                        setMark(tail, Mark::FreeStart);
                    }
                    allocatedBytes_ += needed * Quantum;
                    peakAllocatedBytes_ = std::max(peakAllocatedBytes_, allocatedBytes_);
                    return storage_ + start * Quantum;
                }
            }
            begin = end;
        }
    }

    if (allocationFailures_ != std::numeric_limits<uint32_t>::max()) {
        ++allocationFailures_;
    }
    return nullptr;
}

void ArenaBackend::deallocate(void* storage, size_t size, size_t alignment,
                              PayloadCapacity capacity) noexcept {
    const Region range = region(capacity);
    if (!storage || !validRequest(size, alignment, range)) {
        return;
    }
    const auto address = reinterpret_cast<uintptr_t>(storage);
    const auto base = reinterpret_cast<uintptr_t>(storage_);
    if (address < base || (address & (alignment - 1)) != 0) {
        return;
    }
    const auto offset = address - base;
    if (offset % Quantum != 0 || offset < range.begin * Quantum || offset >= range.end * Quantum) {
        return;
    }
    const size_t start = offset / Quantum;
    const std::lock_guard<Mutex> lock(mutex_);
    if (mark(start) != Mark::UsedStart) {
        return;
    }
    const size_t end = blockEnd(start, range.end);
    if (end - start != size / Quantum + (size % Quantum != 0)) {
        return;
    }

    size_t previous = start;
    if (start > range.begin) {
        do {
            --previous;
        } while (previous > range.begin && mark(previous) == Mark::Interior);
    }
    const bool mergePrevious = previous != start && mark(previous) == Mark::FreeStart;
    setMark(start, mergePrevious ? Mark::Interior : Mark::FreeStart);
    if (end < range.end && mark(end) == Mark::FreeStart) {
        setMark(end, Mark::Interior);
    }
    allocatedBytes_ -= (end - start) * Quantum;
}

size_t ArenaBackend::largestFree(Region range) const noexcept {
    size_t largest = 0;
    for (size_t begin = range.begin; begin < range.end;) {
        const size_t end = blockEnd(begin, range.end);
        if (mark(begin) == Mark::FreeStart) {
            largest = std::max(largest, (end - begin) * Quantum);
        }
        begin = end;
    }
    return largest;
}

PayloadAllocationBackend::Statistics ArenaBackend::statistics() const noexcept {
    const std::lock_guard<Mutex> lock(mutex_);
    const size_t largest = std::max(largestFree(region(PayloadCapacity::Ordinary)),
                                    largestFree(region(PayloadCapacity::Lifecycle)));
    return {allocatedBytes_, peakAllocatedBytes_, largest, allocationAttempts_, allocationFailures_};
}
