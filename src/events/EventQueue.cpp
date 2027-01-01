#include "EventQueue.h"

#include <limits>

// --------------------------------------------------
// Initialization
// --------------------------------------------------

bool EventQueue::begin()
{
    if (_mutex != nullptr &&
        _available != nullptr)
    {
        return true;
    }

    _mutex = xSemaphoreCreateMutexStatic(
        &_mutexStorage
    );

    if (_mutex == nullptr)
    {
        return false;
    }

    _available = xSemaphoreCreateCountingStatic(
        Capacity,
        0,
        &_availableStorage
    );

    if (_available == nullptr)
    {
        vSemaphoreDelete(_mutex);
        _mutex = nullptr;

        return false;
    }

    return true;
}

// --------------------------------------------------
// Circular buffer indexing
// --------------------------------------------------

size_t EventQueue::nextIndex(size_t index) const
{
    return (index + 1) % Capacity;
}

// --------------------------------------------------
// Publish
// --------------------------------------------------

PublishResult EventQueue::publish(
    const Event& event)
{
    if (_mutex == nullptr ||
        _available == nullptr)
    {
        return PublishResult::NotInitialized;
    }

    if (event.id() == 0)
    {
        return PublishResult::InvalidEvent;
    }

    xSemaphoreTake(_mutex, portMAX_DELAY);

    // Replace an existing pending event.

    if (event.policy().queue ==
        QueuePolicy::ReplacePending)
    {
        size_t index = _head;

        for (size_t i = 0; i < _count; ++i)
        {
            if (_buffer[index].id() == event.id())
            {
                _buffer[index] = event;

                xSemaphoreGive(_mutex);

                return PublishResult::Replaced;
            }

            index = nextIndex(index);
        }
    }

    // No replacement was possible.

    if (_count == Capacity)
    {
        xSemaphoreGive(_mutex);

        return PublishResult::QueueFull;
    }

    // Append the new event.

    _buffer[_tail] = event;

    _tail = nextIndex(_tail);

    ++_count;

    // Signal that another event is available.

    xSemaphoreGive(_available);

    xSemaphoreGive(_mutex);

    return PublishResult::Enqueued;
}

// --------------------------------------------------
// Receive
// --------------------------------------------------

bool EventQueue::receive(
    Event& event,
    TickType_t timeout)
{
    if (_mutex == nullptr ||
        _available == nullptr)
    {
        return false;
    }

    // Wait until an event becomes available.

    if (xSemaphoreTake(
            _available,
            timeout
        ) != pdTRUE)
    {
        return false;
    }

    // Obtain exclusive access to the buffer.

    xSemaphoreTake(_mutex, portMAX_DELAY);

    event = _buffer[_head];

    _head = nextIndex(_head);

    --_count;

    xSemaphoreGive(_mutex);

    return true;
}

// --------------------------------------------------
// Queue status
// --------------------------------------------------

size_t EventQueue::size() const
{
    if (_mutex == nullptr)
    {
        return 0;
    }

    xSemaphoreTake(_mutex, portMAX_DELAY);

    const size_t count = _count;

    xSemaphoreGive(_mutex);

    return count;
}

bool EventQueue::empty() const
{
    return size() == 0;
}

// --------------------------------------------------
// Scheduler queue (caller holds the scheduler lock)
// --------------------------------------------------

namespace
{
constexpr uint8_t flag(QueueEntryFlag value)
{
    return static_cast<uint8_t>(value);
}

constexpr uint8_t PriorityBits = 2;
constexpr uint8_t PriorityMask = (1u << PriorityBits) - 1;

bool singleSubscriber(uint16_t subscribers)
{
    return subscribers != 0 && (subscribers & (subscribers - 1)) == 0;
}

void increment(uint32_t& value)
{
    if (value != std::numeric_limits<uint32_t>::max())
    {
        ++value;
    }
}
}

QueueEventType QueueEntry::type() const
{
    return static_cast<QueueEventType>(typeAndPriority >> PriorityBits);
}

QueuePriority QueueEntry::priority() const
{
    return static_cast<QueuePriority>(typeAndPriority & PriorityMask);
}

bool QueueEntry::has(QueueEntryFlag value) const
{
    return (flags & flag(value)) != 0;
}

SchedulerEventQueue::SchedulerEventQueue(DeliveryOrder& order, uint64_t& generation)
    : _order(order), _lastGeneration(generation)
{
}

bool SchedulerEventQueue::validAdmission(const Admission& admission, bool lifecycle)
{
    if (admission.topic == 0 || admission.priority > QueuePriority::High)
    {
        return false;
    }
    if (admission.type == QueueEventType::Notification)
    {
        return !lifecycle && admission.pendingSubscribers != 0 &&
               admission.responseIndex == NoResponse;
    }
    if (admission.type == QueueEventType::ExecutionIntent)
    {
        return !lifecycle && !admission.payload && singleSubscriber(admission.pendingSubscribers) &&
               admission.responseIndex == NoResponse && !admission.replaceable;
    }
    return admission.type == QueueEventType::Request &&
           admission.pendingSubscribers == 0 && !admission.replaceable &&
           (lifecycle ? admission.responseIndex == LifecycleResponse :
                        admission.responseIndex < LifecycleResponse);
}

void SchedulerEventQueue::writeAdmission(QueueEntry& entry, const Admission& admission)
{
    entry.payload = admission.payload;
    entry.pendingSubscribers = admission.pendingSubscribers;
    entry.topic = admission.topic;
    entry.typeAndPriority = (static_cast<uint8_t>(admission.type) << PriorityBits) |
                            static_cast<uint8_t>(admission.priority);
    entry.responseIndex = admission.responseIndex;
    entry.flags = (entry.flags & flag(QueueEntryFlag::Lifecycle)) | flag(QueueEntryFlag::Committed);
    if (admission.replaceable)
    {
        entry.flags |= flag(QueueEntryFlag::Replaceable);
    }
}

bool SchedulerEventQueue::dispatchable(const QueueEntry& entry)
{
    return entry.has(QueueEntryFlag::Committed) && !entry.has(QueueEntryFlag::HandoverPending);
}

bool SchedulerEventQueue::replaceable(const QueueEntry& entry)
{
    return dispatchable(entry) && entry.type() == QueueEventType::Notification &&
           entry.has(QueueEntryFlag::Replaceable) && !entry.has(QueueEntryFlag::Lifecycle) &&
           !entry.has(QueueEntryFlag::DeliveryStarted);
}

bool SchedulerEventQueue::included(Eligibility eligible, uint8_t slot)
{
    return (eligible & (Eligibility{1} << slot)) != 0;
}

bool SchedulerEventQueue::current(EntryId id) const
{
    return id && id._slot < Capacity && _entries[id._slot].flags != 0 &&
           _generations[id._slot] == id._generation;
}

SchedulerEventQueue::EntryId SchedulerEventQueue::renew(uint8_t slot)
{
    // Callers reject exhaustion before issuing a new identity. Reusing a
    // generation could validate a stale ID or alias an outstanding watermark.
    _generations[slot] = ++_lastGeneration;
    return EntryId(slot, _lastGeneration);
}

SchedulerEventQueue::Result SchedulerEventQueue::reject(Result result)
{
    increment(_diagnostics.admissionRejections);
    return result;
}

SchedulerEventQueue::Result SchedulerEventQueue::reserve(AdmissionClass admissionClass, EntryId& id)
{
    const bool lifecycle = admissionClass == AdmissionClass::Lifecycle;
    if (!lifecycle && admissionClass != AdmissionClass::Ordinary)
    {
        return reject(Result::InvalidEvent);
    }
    if (current(id))
    {
        return reject(Result::InvalidState);
    }
    if (_lastGeneration == UINT64_MAX)
    {
        return reject(Result::GenerationExhausted);
    }

    const size_t first = lifecycle ? OrdinaryCapacity : 0;
    const size_t end = lifecycle ? Capacity : OrdinaryCapacity;
    for (size_t slot = first; slot < end; ++slot)
    {
        auto& entry = _entries[slot];
        if (entry.flags != 0)
        {
            continue;
        }
        entry.flags = flag(QueueEntryFlag::Reserved);
        if (lifecycle)
        {
            entry.flags |= flag(QueueEntryFlag::Lifecycle);
            ++_diagnostics.lifecycleReservations;
        }
        else
        {
            ++_diagnostics.ordinaryReservations;
        }
        if (++_diagnostics.occupancy > _diagnostics.peakOccupancy)
        {
            _diagnostics.peakOccupancy = _diagnostics.occupancy;
        }
        id = renew(static_cast<uint8_t>(slot));
        return Result::Ok;
    }
    return reject(Result::Full);
}

SchedulerEventQueue::Result SchedulerEventQueue::commit(EntryId id, const Admission& admission)
{
    if (!current(id))
    {
        return reject(Result::InvalidId);
    }
    auto& entry = _entries[id._slot];
    if (!entry.has(QueueEntryFlag::Reserved))
    {
        return reject(Result::InvalidState);
    }
    const bool lifecycle = entry.has(QueueEntryFlag::Lifecycle);
    if (!validAdmission(admission, lifecycle))
    {
        return reject(Result::InvalidEvent);
    }
    if (!_order.append(id._slot))
    {
        return reject(Result::InvalidState);
    }

    if (lifecycle)
    {
        --_diagnostics.lifecycleReservations;
    }
    else
    {
        --_diagnostics.ordinaryReservations;
    }
    writeAdmission(entry, admission);
    entry.admittedMs = admission.admittedMs;
    return Result::Ok;
}

SchedulerEventQueue::Result SchedulerEventQueue::rollback(EntryId id)
{
    if (!current(id))
    {
        return Result::InvalidId;
    }
    auto& entry = _entries[id._slot];
    if (!entry.has(QueueEntryFlag::Reserved))
    {
        return Result::InvalidState;
    }

    if (entry.has(QueueEntryFlag::Lifecycle))
    {
        --_diagnostics.lifecycleReservations;
    }
    else
    {
        --_diagnostics.ordinaryReservations;
    }
    entry = QueueEntry{};
    --_diagnostics.occupancy;
    return Result::Ok;
}

SchedulerEventQueue::EntryId SchedulerEventQueue::inspect(size_t slot, QueueEntry& entry) const
{
    if (slot >= Capacity || !_entries[slot].has(QueueEntryFlag::Committed))
    {
        return {};
    }
    entry = _entries[slot];
    return EntryId(static_cast<uint8_t>(slot), _generations[slot]);
}

SchedulerEventQueue::EntryId SchedulerEventQueue::select(Eligibility eligible) const
{
    Selection selection;
    for (uint8_t i = 0; i < _order.count(); ++i)
    {
        const uint8_t slot = _order.at(i);
        if (slot >= Capacity)
        {
            continue;
        }
        const auto& entry = _entries[slot];
        if (!included(eligible, slot) || !dispatchable(entry))
        {
            continue;
        }
        if (selection.consider(slot, entry.priority(), entry.bypassCount))
        {
            break;
        }
    }
    return selection.identifier < Capacity
        ? EntryId(selection.identifier, _generations[selection.identifier]) : EntryId{};
}

bool SchedulerEventQueue::Selection::consider(
    uint8_t candidate, QueuePriority candidatePriority, uint8_t bypassCount)
{
    const bool protectedCandidate = bypassCount >= BypassLimit;
    if (protectedCandidate || identifier == DeliveryOrder::InvalidIdentifier || candidatePriority > priority)
    {
        identifier = candidate;
        priority = candidatePriority;
    }
    return protectedCandidate;
}

SchedulerEventQueue::Result SchedulerEventQueue::replace(
    EntryId id, const Admission& admission, PayloadHandle& displaced)
{
    if (!current(id))
    {
        return reject(Result::InvalidId);
    }
    auto& entry = _entries[id._slot];
    if (!replaceable(entry))
    {
        return reject(Result::Protected);
    }
    if (!validAdmission(admission, false) || admission.type != QueueEventType::Notification ||
        !admission.replaceable || admission.topic != entry.topic ||
        (admission.payload && admission.payload == entry.payload))
    {
        return reject(Result::InvalidEvent);
    }
    if (_lastGeneration == UINT64_MAX)
    {
        return reject(Result::GenerationExhausted);
    }

    displaced = entry.payload;
    writeAdmission(entry, admission);
    renew(id._slot);
    increment(_diagnostics.replacements);
    return Result::Ok;
}

SchedulerEventQueue::Result SchedulerEventQueue::evict(
    EntryId id, QueuePriority incomingPriority, PayloadHandle& displaced)
{
    if (!current(id))
    {
        return reject(Result::InvalidId);
    }
    if (incomingPriority > QueuePriority::High)
    {
        return reject(Result::InvalidEvent);
    }
    const auto& entry = _entries[id._slot];
    if (!replaceable(entry) || incomingPriority <= entry.priority())
    {
        return reject(Result::Protected);
    }

    const auto payload = entry.payload;
    if (!remove(id._slot))
    {
        return reject(Result::InvalidState);
    }
    displaced = payload;
    increment(_diagnostics.evictions);
    return Result::Ok;
}

SchedulerEventQueue::Result SchedulerEventQueue::cancelRequest(EntryId id, QueueEntry& removed)
{
    return cancel(id, QueueEventType::Request, removed);
}

SchedulerEventQueue::Result SchedulerEventQueue::cancelExecutionIntent(EntryId id, QueueEntry& removed)
{
    return cancel(id, QueueEventType::ExecutionIntent, removed);
}

SchedulerEventQueue::Result SchedulerEventQueue::cancel(EntryId id, QueueEventType type, QueueEntry& removed)
{
    if (!current(id))
    {
        return Result::InvalidId;
    }
    const auto& entry = _entries[id._slot];
    if (!dispatchable(entry) || entry.has(QueueEntryFlag::DeliveryStarted))
    {
        return Result::InvalidState;
    }
    if (entry.has(QueueEntryFlag::Lifecycle) || entry.type() != type)
    {
        return Result::Protected;
    }

    const auto snapshot = entry;
    if (!remove(id._slot))
    {
        return Result::InvalidState;
    }
    removed = snapshot;
    increment(_diagnostics.cancellations);
    return Result::Ok;
}

SchedulerEventQueue::Result SchedulerEventQueue::beginHandover(
    EntryId id, uint16_t subscriber, Eligibility eligible, Handover& ticket)
{
    if (!current(id))
    {
        return Result::InvalidId;
    }
    const auto selected = select(eligible);
    if (!selected || selected._slot != id._slot)
    {
        return Result::InvalidState;
    }
    const auto result = claimHandover(id, subscriber, ticket._claim);
    if (result != Result::Ok)
    {
        return result;
    }

    const auto priority = _entries[id._slot].priority();
    ticket._eligible = 0;
    ticket._watermark = _lastGeneration;
    for (uint8_t slot = 0; slot < Capacity; ++slot)
    {
        const auto& candidate = _entries[slot];
        if (included(eligible, slot) && dispatchable(candidate) && candidate.priority() < priority)
        {
            ticket._eligible |= Eligibility{1} << slot;
        }
    }
    return Result::Ok;
}

SchedulerEventQueue::Result SchedulerEventQueue::finishHandover(
    Handover& ticket, bool successful, Eligibility eligible, Delivery& delivery)
{
    const auto result = settleHandover(ticket._claim, successful, delivery);
    if (result == Result::Ok && successful)
    {
        countBypasses(ticket, eligible);
    }
    return result;
}

SchedulerEventQueue::Result SchedulerEventQueue::claimHandover(EntryId id, uint16_t subscriber, Claim& claim)
{
    if (!current(id))
    {
        return Result::InvalidId;
    }
    auto& entry = _entries[id._slot];
    if (!dispatchable(entry) || claim.id)
    {
        return Result::InvalidState;
    }
    if (entry.type() == QueueEventType::Request)
    {
        if (subscriber != 0)
        {
            return Result::InvalidEvent;
        }
    }
    else if (!singleSubscriber(subscriber) || (entry.pendingSubscribers & subscriber) == 0)
    {
        return Result::InvalidEvent;
    }

    entry.flags |= flag(QueueEntryFlag::HandoverPending);
    claim.id = id;
    claim.subscriber = subscriber;
    return Result::Ok;
}

SchedulerEventQueue::Result SchedulerEventQueue::settleHandover(Claim& claim, bool successful, Delivery& delivery)
{
    if (!current(claim.id))
    {
        return Result::InvalidId;
    }
    const uint8_t slot = claim.id._slot;
    auto& entry = _entries[slot];
    if (!entry.has(QueueEntryFlag::HandoverPending))
    {
        return Result::InvalidState;
    }

    if (!successful)
    {
        delivery = Delivery{};
        claim = Claim{};
        entry.flags &= ~flag(QueueEntryFlag::HandoverPending);
        return Result::Ok;
    }

    const auto remaining = static_cast<uint16_t>(entry.pendingSubscribers & ~claim.subscriber);
    Delivery completed;
    if (remaining == 0)
    {
        completed.payload = entry.payload;
        if (!remove(slot))
        {
            return Result::InvalidState;
        }
        completed.removed = true;
    }
    else
    {
        entry.pendingSubscribers = remaining;
        entry.flags &= ~flag(QueueEntryFlag::HandoverPending);
        entry.flags |= flag(QueueEntryFlag::DeliveryStarted);
    }
    claim = Claim{};
    delivery = completed;
    return Result::Ok;
}

void SchedulerEventQueue::countBypasses(const Handover& ticket, Eligibility eligible)
{
    eligible &= ticket._eligible;
    for (uint8_t slot = 0; slot < Capacity; ++slot)
    {
        if (included(eligible, slot))
        {
            countBypass(EntryId(slot, _generations[slot]), ticket._watermark);
        }
    }
}

void SchedulerEventQueue::countBypass(EntryId id, uint64_t watermark)
{
    if (current(id) && dispatchable(_entries[id._slot]))
    {
        countBypass(_entries[id._slot].bypassCount, id._generation, watermark);
    }
}

void SchedulerEventQueue::countBypass(uint8_t& count, uint64_t generation, uint64_t watermark)
{
    if (generation != 0 && generation <= watermark && count < BypassLimit)
    {
        ++count;
    }
}

bool SchedulerEventQueue::remove(uint8_t slot)
{
    if (!_order.remove(slot))
    {
        return false;
    }
    _entries[slot] = QueueEntry{};
    --_diagnostics.occupancy;
    return true;
}
