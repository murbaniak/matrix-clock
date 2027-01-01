#include "PayloadManager.h"

#include <limits>

PayloadCapacity PayloadManager::capacityOf(size_t slot) noexcept {
    return slot < DescriptorCapacity - LifecycleCapacity
        ? PayloadCapacity::Ordinary : PayloadCapacity::Lifecycle;
}

void* PayloadManager::inlineAddress(size_t slot) noexcept {
#if MATRIX_PAYLOAD_SMALL_FAST_PATH
    return inlineBuffers_[slot].bytes;
#else
    (void)slot;
    return nullptr;
#endif
}

PayloadManager::Descriptor* PayloadManager::findLocked(Handle handle) noexcept {
    const size_t slot = index(handle);
    if (!handle || slot >= DescriptorCapacity) {
        return nullptr;
    }
    auto& descriptor = descriptors_[slot];
    if (descriptor.state == State::Free || descriptor.generation != (handle.value_ >> 8)) {
        return nullptr;
    }
    return &descriptor;
}

PayloadManager::Result PayloadManager::checkOwnerLocked(
    Handle handle, Owner owner, Descriptor*& descriptor) noexcept {
    descriptor = findLocked(handle);
    if (!descriptor) {
        return rejectLocked(Result::InvalidHandle);
    }
    if (owner == 0 || descriptor->owner != owner) {
        return rejectLocked(Result::InvalidOwner);
    }
    return Result::Ok;
}

PayloadManager::Result PayloadManager::rejectLocked(Result reason) noexcept {
    auto& count = diagnostics_.rejections[static_cast<size_t>(reason)];
    if (count != std::numeric_limits<uint32_t>::max()) {
        ++count;
    }
    return reason;
}

PayloadManager::Result PayloadManager::reject(Result reason) noexcept {
    const std::lock_guard<std::mutex> lock(mutex_);
    return rejectLocked(reason);
}

PayloadManager::Result PayloadManager::reserveStorage(
    Owner owner, PayloadCapacity capacity, bool sensitive, const Type& type, Handle& handle) noexcept {
    if (owner == 0) {
        return reject(Result::InvalidOwner);
    }
    if (handle || (capacity != PayloadCapacity::Ordinary && capacity != PayloadCapacity::Lifecycle)) {
        return reject(Result::InvalidState);
    }

    const bool lifecycle = capacity == PayloadCapacity::Lifecycle;
    const size_t ordinaryCapacity = DescriptorCapacity - LifecycleCapacity;
    const size_t first = lifecycle ? ordinaryCapacity : 0;
    const size_t count = lifecycle ? LifecycleCapacity : ordinaryCapacity;
    size_t slot = DescriptorCapacity;
    uint32_t previousGeneration = 0;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        auto& next = lifecycle ? nextLifecycle_ : nextOrdinary_;
        for (size_t attempt = 0; attempt < count; ++attempt) {
            const size_t candidate = first + next;
            if (++next == count) {
                next = 0;
            }
            auto& descriptor = descriptors_[candidate];
            if (descriptor.state != State::Free) {
                continue;
            }
            slot = candidate;
            previousGeneration = descriptor.generation;
            descriptor.generation = previousGeneration == MaxGeneration ? 1 : previousGeneration + 1;
            descriptor.state = State::Allocating;
            descriptor.type = &type;
            descriptor.owner = owner;
            descriptor.sensitive = sensitive;
            ++diagnostics_.inUse;
            if (diagnostics_.inUse > diagnostics_.peakInUse) {
                diagnostics_.peakInUse = diagnostics_.inUse;
            }
            if (lifecycle && ++diagnostics_.lifecycleInUse > diagnostics_.peakLifecycleInUse) {
                diagnostics_.peakLifecycleInUse = diagnostics_.lifecycleInUse;
            }
            break;
        }
        if (slot == DescriptorCapacity) {
            return rejectLocked(Result::DescriptorsExhausted);
        }
    }

    void* storage = nullptr;
#if MATRIX_PAYLOAD_SMALL_FAST_PATH
    if (type.size <= MATRIX_PAYLOAD_INLINE_CAPACITY && type.alignment <= InlineAlignment) {
        storage = inlineAddress(slot);
    }
#endif
    const bool usesInline = storage != nullptr;
    if (!usesInline) {
        storage = backend_.allocate(type.size, type.alignment, capacity);
    }
    const std::lock_guard<std::mutex> lock(mutex_);
    auto& descriptor = descriptors_[slot];
    if (!storage) {
        // This generation never escaped the manager.
        descriptor.generation = previousGeneration;
        freeLocked(slot);
        return rejectLocked(Result::AllocationFailed);
    }
    if (previousGeneration == MaxGeneration &&
        diagnostics_.generationWraps != std::numeric_limits<uint32_t>::max()) {
        ++diagnostics_.generationWraps;
    }
    descriptor.storage = storage;
    descriptor.state = State::Reserved;
    auto& usage = usesInline ? diagnostics_.inlineStorage : diagnostics_.backendStorage;
    if (usage.allocations != std::numeric_limits<uint32_t>::max()) {
        ++usage.allocations;
    }
    if (++usage.inUse > usage.peakInUse) {
        usage.peakInUse = usage.inUse;
    }
    handle = Handle((descriptor.generation << 8) | static_cast<uint32_t>(slot));
    return Result::Ok;
}

PayloadManager::Result PayloadManager::beginConstruction(
    Handle handle, Owner owner, const Type& type, void*& storage) noexcept {
    const std::lock_guard<std::mutex> lock(mutex_);
    Descriptor* descriptor;
    const Result result = checkOwnerLocked(handle, owner, descriptor);
    if (result != Result::Ok) {
        return result;
    }
    if (descriptor->state != State::Reserved) {
        return rejectLocked(Result::InvalidState);
    }
    if (descriptor->type != &type) {
        return rejectLocked(Result::WrongType);
    }
    descriptor->state = State::Constructing;
    storage = descriptor->storage;
    return Result::Ok;
}

PayloadManager::Result PayloadManager::finishConstruction(Handle handle, bool constructed) noexcept {
    const size_t slot = index(handle);
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        auto& descriptor = descriptors_[slot];
        if (constructed) {
            descriptor.state = State::Constructed;
            return Result::Ok;
        }
        descriptor.state = State::Reclaiming;
        descriptor.owner = 0;
        rejectLocked(Result::ConstructionFailed);
    }
    reclaim(slot, false);
    return Result::ConstructionFailed;
}

PayloadManager::Result PayloadManager::publish(Handle handle, Owner owner) noexcept {
    const std::lock_guard<std::mutex> lock(mutex_);
    Descriptor* descriptor;
    const Result result = checkOwnerLocked(handle, owner, descriptor);
    if (result != Result::Ok) {
        return result;
    }
    if (descriptor->state != State::Constructed) {
        return rejectLocked(Result::InvalidState);
    }
    descriptor->state = State::Owned;
    return Result::Ok;
}

PayloadManager::Result PayloadManager::rollback(Handle handle, Owner owner) noexcept {
    bool constructed;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        Descriptor* descriptor;
        const Result result = checkOwnerLocked(handle, owner, descriptor);
        if (result != Result::Ok) {
            return result;
        }
        constructed = descriptor->state == State::Constructed;
        if (!constructed && descriptor->state != State::Reserved) {
            return rejectLocked(Result::InvalidState);
        }
        descriptor->state = State::Reclaiming;
        descriptor->owner = 0;
    }
    reclaim(index(handle), constructed);
    return Result::Ok;
}

PayloadManager::Result PayloadManager::transfer(
    Handle handle, Owner currentOwner, Owner nextOwner) noexcept {
    const std::lock_guard<std::mutex> lock(mutex_);
    Descriptor* descriptor;
    const Result result = checkOwnerLocked(handle, currentOwner, descriptor);
    if (result != Result::Ok) {
        return result;
    }
    if (nextOwner == 0) {
        return rejectLocked(Result::InvalidOwner);
    }
    if (descriptor->state != State::Owned && descriptor->state != State::Reserved &&
        descriptor->state != State::Constructed) {
        return rejectLocked(Result::InvalidState);
    }
    descriptor->owner = nextOwner;
    return Result::Ok;
}

PayloadManager::Result PayloadManager::release(Handle handle, Owner owner) noexcept {
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        Descriptor* descriptor;
        const Result result = checkOwnerLocked(handle, owner, descriptor);
        if (result != Result::Ok) {
            return result;
        }
        if (descriptor->state != State::Owned) {
            return rejectLocked(Result::InvalidState);
        }
        descriptor->owner = 0;
        descriptor->state = State::Retired;
        if (descriptor->readers != 0) {
            return Result::Ok;
        }
        descriptor->state = State::Reclaiming;
    }
    reclaim(index(handle), true);
    return Result::Ok;
}

PayloadManager::UntypedReadLease::~UntypedReadLease() noexcept {
    reset();
}

PayloadManager::UntypedReadLease::UntypedReadLease(UntypedReadLease&& other) noexcept {
    take(other);
}

PayloadManager::UntypedReadLease& PayloadManager::UntypedReadLease::operator=(
    UntypedReadLease&& other) noexcept {
    if (this != &other) {
        reset();
        take(other);
    }
    return *this;
}

void PayloadManager::UntypedReadLease::take(UntypedReadLease& other) noexcept {
    manager_ = other.manager_;
    handle_ = other.handle_;
    payload_ = other.payload_;
    type_ = other.type_;
    other.clear();
}

void PayloadManager::UntypedReadLease::clear() noexcept {
    manager_ = nullptr;
    handle_ = {};
    payload_ = nullptr;
    type_ = nullptr;
}

void PayloadManager::UntypedReadLease::reset() noexcept {
    if (manager_) {
        auto* manager = manager_;
        const auto handle = handle_;
        clear();
        manager->endRead(handle);
    }
}

PayloadManager::Result PayloadManager::read(Handle handle, UntypedReadLease& lease) noexcept {
    return beginRead(handle, nullptr, lease);
}

PayloadManager::Result PayloadManager::beginRead(
    Handle handle, const Type* expectedType, UntypedReadLease& lease) noexcept {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (lease) {
        return rejectLocked(Result::InvalidState);
    }
    auto* descriptor = findLocked(handle);
    if (!descriptor) {
        return rejectLocked(Result::InvalidHandle);
    }
    if (descriptor->state != State::Owned) {
        return rejectLocked(Result::InvalidState);
    }
    if (expectedType && descriptor->type != expectedType) {
        return rejectLocked(Result::WrongType);
    }
    if (descriptor->readers == std::numeric_limits<uint8_t>::max()) {
        return rejectLocked(Result::ReaderLimit);
    }
    ++descriptor->readers;
    lease.manager_ = this;
    lease.handle_ = handle;
    lease.payload_ = descriptor->storage;
    lease.type_ = descriptor->type;
    return Result::Ok;
}

void PayloadManager::endRead(Handle handle) noexcept {
    const size_t slot = index(handle);
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        // A live lease pins this descriptor and its generation.
        auto& descriptor = descriptors_[slot];
        if (--descriptor.readers != 0 || descriptor.state != State::Retired) {
            return;
        }
        descriptor.state = State::Reclaiming;
    }
    reclaim(slot, true);
}

void PayloadManager::reclaim(size_t slot, bool constructed) noexcept {
    // Only the caller that transitioned to Reclaiming can free this slot.
    const auto& descriptor = descriptors_[slot];
    const auto& type = *descriptor.type;
    if (constructed) {
        type.destroy(descriptor.storage);
    }
    if (descriptor.sensitive) {
        auto* bytes = static_cast<volatile unsigned char*>(descriptor.storage);
        for (size_t remaining = type.size; remaining != 0; --remaining) {
            *bytes++ = 0;
        }
    }
    if (descriptor.storage != inlineAddress(slot)) {
        backend_.deallocate(descriptor.storage, type.size, type.alignment, capacityOf(slot));
    }

    const std::lock_guard<std::mutex> lock(mutex_);
    freeLocked(slot);
}

void PayloadManager::freeLocked(size_t slot) noexcept {
    auto& descriptor = descriptors_[slot];
    if (descriptor.storage) {
        auto& usage = descriptor.storage == inlineAddress(slot)
            ? diagnostics_.inlineStorage : diagnostics_.backendStorage;
        --usage.inUse;
    }
    const auto generation = descriptor.generation;
    descriptor = Descriptor{};
    descriptor.generation = generation;
    --diagnostics_.inUse;
    if (capacityOf(slot) == PayloadCapacity::Lifecycle) {
        --diagnostics_.lifecycleInUse;
    }
}

PayloadManager::Diagnostics PayloadManager::diagnostics() const noexcept {
    const std::lock_guard<std::mutex> lock(mutex_);
    return diagnostics_;
}
