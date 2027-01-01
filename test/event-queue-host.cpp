#include "src/events/EventQueue.h"

#include <array>
#include <cstring>
#include <iostream>
#include <limits>
#include <mutex>
#include <random>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace {
using Queue = SchedulerEventQueue;
using Id = Queue::EntryId;
using Result = Queue::Result;
using Mask = Queue::Eligibility;
using Priority = QueuePriority;
using Kind = QueueEventType;
using Class = Queue::AdmissionClass;
using Flag = QueueEntryFlag;
constexpr auto All = ~Mask{0};

#define CHECK(condition) do { if (!(condition)) { \
    throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #condition); \
} } while (false)

static_assert(sizeof(QueueEntry) == 16, "host queue entry layout");
static_assert(sizeof(Id) >= sizeof(uint64_t) + sizeof(uint8_t), "host ID must fit a 64-bit generation and slot");
static_assert(!std::is_copy_constructible<Queue::Handover>::value, "handover tickets must be unique");

struct QueueFixture {
    explicit QueueFixture(uint64_t initialGeneration = 0) : generation(initialGeneration), queue(order, generation) {}

    DeliveryOrder order;
    uint64_t generation;
    Queue queue;
};

// Synthetic nonzero tokens are only copied and compared by the queue. The
// tests never pass them to PayloadManager or dereference payload storage.
PayloadHandle token(uint32_t value) {
    static_assert(std::is_trivially_copyable<PayloadHandle>::value &&
                  sizeof(PayloadHandle) == sizeof(value), "32-bit handle representation");
    PayloadHandle handle;
    std::memcpy(&handle, &value, sizeof(value));
    return handle;
}

Mask bit(Id id) {
    CHECK(id);
    return Mask{1} << id.slot();
}

Queue::Admission notification(uint8_t topic = 1, Priority priority = Priority::Normal,
                              uint16_t subscribers = 1, PayloadHandle payload = {}) {
    Queue::Admission admission;
    admission.topic = topic;
    admission.priority = priority;
    admission.pendingSubscribers = subscribers;
    admission.payload = payload;
    admission.replaceable = true;
    return admission;
}

Queue::Admission request(uint8_t response = 0, PayloadHandle payload = {}) {
    Queue::Admission admission;
    admission.topic = 2;
    admission.type = Kind::Request;
    admission.responseIndex = response;
    admission.payload = payload;
    return admission;
}

Id reserve(Queue& queue, Class capacity = Class::Ordinary) {
    Id id;
    CHECK(queue.reserve(capacity, id) == Result::Ok);
    CHECK(id);
    return id;
}

Id enqueue(Queue& queue, const Queue::Admission& admission, Class capacity = Class::Ordinary) {
    const auto id = reserve(queue, capacity);
    CHECK(queue.commit(id, admission) == Result::Ok);
    return id;
}

QueueEntry entry(const Queue& queue, Id id) {
    QueueEntry value;
    CHECK(queue.inspect(id.slot(), value));
    return value;
}

void selected(const Queue& queue, Id expected, Mask eligible = All) {
    CHECK(bit(queue.select(eligible)) == bit(expected));
}

uint16_t firstSubscriber(const QueueEntry& value) {
    if (value.type() == Kind::Request) {
        return 0;
    }
    for (unsigned i = 0; i < 16; ++i) {
        const auto subscriber = uint16_t{1} << i;
        if (value.pendingSubscribers & subscriber) {
            return static_cast<uint16_t>(subscriber);
        }
    }
    throw std::runtime_error("committed notification has no pending subscriber");
}

Queue::Delivery handover(Queue& queue, Id id, uint16_t subscriber, bool success = true,
                         Mask claim = All, Mask confirm = All) {
    Queue::Handover ticket;
    Queue::Delivery delivery;
    CHECK(queue.beginHandover(id, subscriber, claim, ticket) == Result::Ok);
    CHECK(queue.finishHandover(ticket, success, confirm, delivery) == Result::Ok);
    return delivery;
}

void drain(Queue& queue) {
    // At most 16 successful handovers per slot. A bound turns regressions into failures.
    for (size_t i = 0; i < Queue::Capacity * 16; ++i) {
        const auto id = queue.select(All);
        if (!id) {
            break;
        }
        handover(queue, id, firstSubscriber(entry(queue, id)));
    }
    const auto stats = queue.diagnostics();
    CHECK(!stats.occupancy && !stats.ordinaryReservations && !stats.lifecycleReservations);
    CHECK(!queue.select(All));
}

void empty() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    QueueEntry out;
    CHECK(!queue.select(All) && !queue.inspect(0, out) && !queue.inspect(Queue::Capacity, out));
    const auto stats = queue.diagnostics();
    CHECK(!stats.occupancy && !stats.peakOccupancy);
    CHECK(!stats.ordinaryReservations && !stats.lifecycleReservations && !stats.admissionRejections);
    CHECK(!stats.replacements && !stats.evictions && !stats.cancellations);
}

void transactions() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto first = reserve(queue);
    const auto second = reserve(queue);
    const auto rolledBack = reserve(queue);
    CHECK(queue.diagnostics().ordinaryReservations == 3 && !queue.select(All));
    CHECK(queue.rollback(rolledBack) == Result::Ok);
    CHECK(queue.commit(second, notification()) == Result::Ok);
    CHECK(queue.commit(first, notification()) == Result::Ok);
    selected(queue, second);
    CHECK(handover(queue, second, 1).removed);
    selected(queue, first);
    CHECK(queue.diagnostics().peakOccupancy == 3);
    drain(queue);
}

void fifo() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto first = enqueue(queue, notification(1));
    const auto second = enqueue(queue, notification(2));
    const auto third = enqueue(queue, notification(3));
    CHECK(handover(queue, first, 1).removed);
    const auto reused = enqueue(queue, notification(4));
    CHECK(reused.slot() == first.slot());
    selected(queue, second);
    CHECK(handover(queue, second, 1).removed);
    selected(queue, third);
    CHECK(handover(queue, third, 1).removed);
    selected(queue, reused);
    drain(queue);
}

void ordinaryCapacity() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    std::array<Id, 63> ids;
    for (auto& id : ids) {
        id = reserve(queue);
    }
    Id overflow;
    CHECK(queue.reserve(Class::Ordinary, overflow) == Result::Full && !overflow);
    CHECK(queue.diagnostics().occupancy == 63 && queue.diagnostics().ordinaryReservations == 63);
    CHECK(!queue.select(All));
    for (const auto id : ids) {
        CHECK(queue.commit(id, notification()) == Result::Ok);
    }
    CHECK(queue.reserve(Class::Ordinary, overflow) == Result::Full);
    CHECK(queue.diagnostics().admissionRejections == 2);
    drain(queue);
    CHECK(queue.rollback(reserve(queue)) == Result::Ok);
}

void lifecycleCapacity() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    for (size_t i = 0; i < 63; ++i) {
        enqueue(queue, notification());
    }
    const auto lifecycle = reserve(queue, Class::Lifecycle);
    CHECK(lifecycle.slot() == 63);
    CHECK(queue.diagnostics().lifecycleReservations == 1 && queue.diagnostics().occupancy == 64);
    Id overflow;
    CHECK(queue.reserve(Class::Lifecycle, overflow) == Result::Full);
    CHECK(queue.commit(lifecycle, request(7)) == Result::Ok);
    CHECK(entry(queue, lifecycle).has(Flag::Lifecycle));
    CHECK(queue.diagnostics().lifecycleReservations == 0 && queue.diagnostics().peakOccupancy == 64);
    drain(queue);
}

void invalid() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    Id noId;
    CHECK(queue.commit(noId, notification()) == Result::InvalidId);
    CHECK(queue.rollback(noId) == Result::InvalidId);
    CHECK(queue.reserve(static_cast<Class>(255), noId) == Result::InvalidEvent);
    auto ordinary = reserve(queue);
    auto lifecycle = reserve(queue, Class::Lifecycle);
    CHECK(queue.reserve(Class::Ordinary, ordinary) == Result::InvalidState);
    auto responseNotification = notification();
    responseNotification.responseIndex = 0;
    auto badPriority = notification();
    badPriority.priority = static_cast<Priority>(255);
    auto badKind = notification();
    badKind.type = static_cast<Kind>(255);
    auto replaceableRequest = request(7);
    replaceableRequest.replaceable = true;
    for (const auto& metadata : {notification(0), notification(1, Priority::Normal, 0),
                                 responseNotification, request(7), request(8), request(Queue::NoResponse),
                                 badPriority, badKind}) {
        CHECK(queue.commit(ordinary, metadata) == Result::InvalidEvent);
    }
    for (const auto& metadata : {notification(), request(6), request(8), replaceableRequest}) {
        CHECK(queue.commit(lifecycle, metadata) == Result::InvalidEvent);
    }
    CHECK(queue.diagnostics().ordinaryReservations == 1 && queue.diagnostics().lifecycleReservations == 1);
    CHECK(!queue.select(All));
    CHECK(queue.commit(ordinary, notification()) == Result::Ok);
    CHECK(queue.commit(ordinary, notification()) == Result::InvalidState);
    CHECK(queue.rollback(ordinary) == Result::InvalidState);
    Queue::Handover ticket;
    Queue::Delivery delivery;
    CHECK(queue.beginHandover(lifecycle, 0, All, ticket) == Result::InvalidState);
    CHECK(queue.beginHandover(ordinary, 0, All, ticket) == Result::InvalidEvent);
    CHECK(queue.beginHandover(ordinary, 2, All, ticket) == Result::InvalidEvent);
    CHECK(queue.beginHandover(ordinary, 3, All, ticket) == Result::InvalidEvent);
    CHECK(queue.finishHandover(ticket, true, All, delivery) == Result::InvalidId);
    CHECK(queue.rollback(lifecycle) == Result::Ok);
    drain(queue);
}

void priority() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto low = enqueue(queue, notification(1, Priority::Low));
    const auto normal = enqueue(queue, notification(2));
    const auto high = enqueue(queue, notification(3, Priority::High));
    const auto reservation = reserve(queue);
    selected(queue, high);
    selected(queue, normal, bit(normal) | bit(low));
    selected(queue, low, bit(low));
    CHECK(!queue.select(bit(reservation)) && !queue.select(0));
    Queue::Handover ticket;
    CHECK(queue.beginHandover(normal, 1, All, ticket) == Result::InvalidState);
    CHECK(queue.rollback(reservation) == Result::Ok);
    drain(queue);
}

void bypasses() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto older = enqueue(queue, notification(1, Priority::Low));
    const auto blocked = enqueue(queue, notification(2, Priority::Low));
    std::array<Id, 4> high;
    for (auto& id : high) {
        id = enqueue(queue, notification(3, Priority::High));
    }
    const auto younger = enqueue(queue, notification(4, Priority::Low));
    const auto eligible = All & ~bit(blocked);
    std::array<Queue::Handover, 4> tickets;
    for (size_t i = 0; i < tickets.size(); ++i) {
        CHECK(queue.beginHandover(high[i], 1, eligible, tickets[i]) == Result::Ok);
    }
    for (size_t i = 0; i < tickets.size(); ++i) {
        Queue::Delivery delivery;
        CHECK(queue.finishHandover(tickets[i], true, All, delivery) == Result::Ok && delivery.removed);
        const auto expected = i < 3 ? i + 1 : 3;
        CHECK(entry(queue, older).bypassCount == expected);
        CHECK(entry(queue, younger).bypassCount == expected);
    }
    CHECK(entry(queue, blocked).bypassCount == 0);
    enqueue(queue, notification(5, Priority::High));
    selected(queue, older);
    CHECK(handover(queue, older, 1).removed);
    selected(queue, younger);
    drain(queue);
}

void replacement() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto oldPayload = token(11);
    const auto newPayload = token(12);
    const auto first = enqueue(queue, notification(1, Priority::Low, 1, oldPayload));
    const auto second = enqueue(queue, notification(2, Priority::Low));
    const auto high = enqueue(queue, notification(3, Priority::High));
    handover(queue, high, 1);
    CHECK(entry(queue, first).bypassCount == 1);
    PayloadHandle displaced = token(99);
    CHECK(queue.replace(first, notification(9, Priority::Low), displaced) == Result::InvalidEvent);
    CHECK(displaced == token(99) && entry(queue, first).payload == oldPayload);
    CHECK(queue.replace(first, notification(1, Priority::Low, 3, newPayload), displaced) == Result::Ok);
    CHECK(displaced == oldPayload);
    CHECK(queue.replace(first, notification(1, Priority::Low), displaced) == Result::InvalidId);
    QueueEntry value;
    const auto renewed = queue.inspect(first.slot(), value);
    CHECK(renewed && value.bypassCount == 1 && value.payload == newPayload && value.pendingSubscribers == 3);
    selected(queue, renewed, bit(renewed) | bit(second));
    CHECK(queue.diagnostics().replacements == 1 && queue.diagnostics().occupancy == 2);
    drain(queue);
}

void eviction() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto replaceable = enqueue(queue, notification(1, Priority::Low, 1, token(21)));
    const auto req = enqueue(queue, request());
    const auto lifecycle = enqueue(queue, request(7), Class::Lifecycle);
    const auto partial = enqueue(queue, notification(3, Priority::Low, 3, token(22)));
    PayloadHandle displaced;
    CHECK(queue.evict(replaceable, Priority::Low, displaced) == Result::Protected);
    CHECK(queue.evict(req, Priority::High, displaced) == Result::Protected);
    CHECK(queue.evict(lifecycle, Priority::High, displaced) == Result::Protected);
    CHECK(!handover(queue, partial, 1, true, bit(partial)).removed);
    CHECK(queue.evict(partial, Priority::High, displaced) == Result::Protected);
    Queue::Handover ticket;
    Queue::Delivery delivery;
    CHECK(queue.beginHandover(replaceable, 1, bit(replaceable), ticket) == Result::Ok);
    CHECK(queue.evict(replaceable, Priority::High, displaced) == Result::Protected);
    CHECK(queue.replace(replaceable, notification(1), displaced) == Result::Protected);
    CHECK(queue.finishHandover(ticket, false, All, delivery) == Result::Ok);
    CHECK(queue.evict(replaceable, Priority::Normal, displaced) == Result::Ok);
    CHECK(displaced == token(21) && queue.diagnostics().evictions == 1);
    drain(queue);
}

void subscribers() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto id = enqueue(queue, notification(1, Priority::Normal, 0x8003, token(31)));
    CHECK(!handover(queue, id, 2).removed);
    auto value = entry(queue, id);
    CHECK(value.pendingSubscribers == 0x8001 && value.has(Flag::DeliveryStarted));
    CHECK(!handover(queue, id, 0x8000).removed);
    CHECK(entry(queue, id).pendingSubscribers == 1 && queue.diagnostics().occupancy == 1);
    const auto last = handover(queue, id, 1);
    CHECK(last.removed && last.payload == token(31));
    CHECK(!queue.inspect(id.slot(), value) && !queue.select(All));
    drain(queue);
}

void abortHandover() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto low = enqueue(queue, notification(1, Priority::Low));
    const auto high = enqueue(queue, notification(2, Priority::High, 3));
    Queue::Handover ticket;
    Queue::Delivery delivery;
    CHECK(queue.beginHandover(high, 2, All, ticket) == Result::Ok);
    CHECK(entry(queue, high).has(Flag::HandoverPending));
    selected(queue, low);
    CHECK(queue.finishHandover(ticket, false, All, delivery) == Result::Ok && !delivery.removed);
    const auto value = entry(queue, high);
    CHECK(value.pendingSubscribers == 3 && !value.has(Flag::DeliveryStarted) && !value.has(Flag::HandoverPending));
    CHECK(entry(queue, low).bypassCount == 0);
    selected(queue, high);
    CHECK(!handover(queue, high, 2).removed);
    CHECK(entry(queue, low).bypassCount == 1);
    drain(queue);
}

void cancellation() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto before = enqueue(queue, request(0));
    const auto target = enqueue(queue, request(6, token(41)));
    const auto after = enqueue(queue, request(1));
    const auto notice = enqueue(queue, notification());
    const auto lifecycle = enqueue(queue, request(7), Class::Lifecycle);
    const auto reservation = reserve(queue);
    QueueEntry removed;
    CHECK(queue.cancelRequest({}, removed) == Result::InvalidId);
    CHECK(queue.cancelRequest(reservation, removed) == Result::InvalidState);
    CHECK(queue.cancelRequest(notice, removed) == Result::Protected);
    CHECK(queue.cancelRequest(lifecycle, removed) == Result::Protected);
    Queue::Handover ticket;
    Queue::Delivery delivery;
    CHECK(queue.beginHandover(target, 0, bit(target), ticket) == Result::Ok);
    CHECK(queue.cancelRequest(target, removed) == Result::InvalidState);
    CHECK(queue.finishHandover(ticket, false, All, delivery) == Result::Ok);
    CHECK(queue.cancelRequest(target, removed) == Result::Ok);
    CHECK(removed.payload == token(41) && removed.responseIndex == 6 &&
          removed.type() == Kind::Request && !removed.has(Flag::DeliveryStarted));
    CHECK(queue.cancelRequest(target, removed) == Result::InvalidId && queue.diagnostics().cancellations == 1);
    selected(queue, before);
    handover(queue, before, 0);
    selected(queue, after);
    CHECK(queue.rollback(reservation) == Result::Ok);
    drain(queue);
}

void watermark() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    std::mutex schedulerLock;
    const auto locked = [&](auto operation) {
        const std::lock_guard<std::mutex> lock(schedulerLock);
        operation();
    };
    Id stable, replaced, reused, first, second, filtered;
    Queue::Handover one, two;
    locked([&] {
        stable = enqueue(queue, notification(1, Priority::Low));
        replaced = enqueue(queue, notification(2, Priority::Low));
        reused = enqueue(queue, notification(3, Priority::Low));
        first = enqueue(queue, notification(4, Priority::High));
        second = enqueue(queue, notification(5, Priority::High));
        filtered = enqueue(queue, notification(6, Priority::Low));
        CHECK(queue.beginHandover(first, 1, All, one) == Result::Ok);
    });
    locked([&] { CHECK(queue.beginHandover(second, 1, All, two) == Result::Ok); });
    locked([&] {
        PayloadHandle displaced;
        CHECK(queue.replace(replaced, notification(2, Priority::Low, 1, token(51)), displaced) == Result::Ok);
        CHECK(queue.evict(reused, Priority::High, displaced) == Result::Ok);
        const auto next = enqueue(queue, notification(7, Priority::Low));
        CHECK(next.slot() == reused.slot());
    });
    locked([&] {
        Queue::Delivery delivery;
        CHECK(queue.finishHandover(two, true, All & ~bit(filtered), delivery) == Result::Ok);
        CHECK(delivery.removed);
    });
    locked([&] {
        Queue::Delivery delivery;
        CHECK(queue.finishHandover(one, true, All, delivery) == Result::Ok && delivery.removed);
        CHECK(entry(queue, stable).bypassCount == 2 && entry(queue, filtered).bypassCount == 1);
        CHECK(entry(queue, replaced).bypassCount == 0 && entry(queue, reused).bypassCount == 0);
        drain(queue);
    });
}

void identity() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto stale = reserve(queue);
    CHECK(queue.rollback(stale) == Result::Ok);
    for (size_t i = 0; i < 65537; ++i) {
        const auto current = reserve(queue);
        CHECK(current.slot() == stale.slot());
        CHECK(queue.rollback(stale) == Result::InvalidId);
        CHECK(queue.rollback(current) == Result::Ok);
    }
    const auto current = enqueue(queue, notification());
    Queue::Handover ticket;
    Queue::Delivery delivery;
    CHECK(queue.beginHandover(stale, 1, All, ticket) == Result::InvalidId);
    CHECK(queue.beginHandover(current, 1, All, ticket) == Result::Ok);
    CHECK(queue.finishHandover(ticket, false, All, delivery) == Result::Ok);
    CHECK(queue.finishHandover(ticket, true, All, delivery) == Result::InvalidId);
    CHECK(queue.beginHandover(current, 1, All, ticket) == Result::Ok);
    CHECK(queue.finishHandover(ticket, true, All, delivery) == Result::Ok && delivery.removed);
    CHECK(queue.finishHandover(ticket, true, All, delivery) == Result::InvalidId);
    drain(queue);
}

void randomized() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    std::mt19937 rng(0x45511601);
    std::array<Id, Queue::Capacity> reservations{};
    size_t cancellations = 0, replacements = 0, evictions = 0, peak = 0;
    for (size_t i = 0; i < 12000; ++i) {
        const auto slot = rng() % Queue::Capacity;
        const auto action = rng() % 10;
        const auto priority = static_cast<Priority>(rng() % 3);
        QueueEntry value;
        const auto id = queue.inspect(slot, value);
        if (action < 4) {
            const bool lifecycle = rng() % 8 == 0;
            Id reserved;
            const auto result = queue.reserve(lifecycle ? Class::Lifecycle : Class::Ordinary, reserved);
            CHECK(result == Result::Ok || result == Result::Full);
            if (result == Result::Ok) {
                CHECK(!reservations[reserved.slot()]);
                reservations[reserved.slot()] = reserved;
            }
        } else if (reservations[slot] && (action == 4 || action == 5)) {
            if (action == 4) {
                CHECK(queue.rollback(reservations[slot]) == Result::Ok);
            } else {
                const auto metadata = slot == 63 ? request(7) : (rng() % 3 == 0 ? request() :
                    notification(1, priority, static_cast<uint16_t>(1 + rng() % 7), token(static_cast<uint32_t>(i + 1))));
                CHECK(queue.commit(reservations[slot], metadata) == Result::Ok);
            }
            reservations[slot] = Id{};
        } else if (id && action == 6) {
            QueueEntry removed;
            const auto result = queue.cancelRequest(id, removed);
            CHECK(result == Result::Ok || result == Result::Protected || result == Result::InvalidState);
            cancellations += result == Result::Ok;
        } else if (id && action == 7) {
            PayloadHandle displaced;
            const auto result = queue.replace(id, notification(1, priority), displaced);
            CHECK(result == Result::Ok || result == Result::Protected);
            replacements += result == Result::Ok;
        } else if (id && action == 8) {
            PayloadHandle displaced;
            const auto result = queue.evict(id, Priority::High, displaced);
            CHECK(result == Result::Ok || result == Result::Protected);
            evictions += result == Result::Ok;
        } else if (action == 9) {
            const auto next = queue.select(All);
            if (next) {
                const bool success = rng() % 4 != 0;
                handover(queue, next, firstSubscriber(entry(queue, next)), success);
            }
        }

        size_t committed = 0, ordinaryReserved = 0, lifecycleReserved = 0;
        for (size_t index = 0; index < Queue::Capacity; ++index) {
            QueueEntry actual;
            if (queue.inspect(index, actual)) {
                CHECK(!reservations[index] && actual.bypassCount <= 3);
                CHECK(actual.has(Flag::Lifecycle) == (index == 63));
                CHECK(actual.has(Flag::Committed) && !actual.has(Flag::HandoverPending));
                CHECK((actual.type() == Kind::Notification) == (actual.pendingSubscribers != 0));
                ++committed;
            } else if (reservations[index]) {
                if (index == 63) {
                    ++lifecycleReserved;
                } else {
                    ++ordinaryReserved;
                }
            }
        }
        const auto stats = queue.diagnostics();
        const auto occupancy = committed + ordinaryReserved + lifecycleReserved;
        peak = occupancy > peak ? occupancy : peak;
        CHECK(stats.occupancy == occupancy && stats.peakOccupancy == peak);
        CHECK(stats.ordinaryReservations == ordinaryReserved && stats.lifecycleReservations == lifecycleReserved);
        CHECK(stats.cancellations == cancellations && stats.replacements == replacements && stats.evictions == evictions);
    }
    for (const auto id : reservations) {
        if (id) {
            CHECK(queue.rollback(id) == Result::Ok);
        }
    }
    drain(queue);
}
Queue::Admission intent(uint8_t operation = 42, Priority priority = Priority::Normal,
                        uint16_t consumer = 0x8000) {
    Queue::Admission admission;
    admission.topic = operation;
    admission.type = Kind::ExecutionIntent;
    admission.priority = priority;
    admission.pendingSubscribers = consumer;
    return admission;
}

void checkIntent(const QueueEntry& value, const Queue::Admission& admission) {
    CHECK(value.type() == Kind::ExecutionIntent && value.topic == admission.topic);
    CHECK(value.priority() == admission.priority && value.pendingSubscribers == admission.pendingSubscribers);
    CHECK(!value.payload && value.responseIndex == Queue::NoResponse);
    CHECK(value.has(Flag::Committed) && !value.has(Flag::Replaceable) && !value.has(Flag::Lifecycle));
}

void executionAdmission() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto admission = intent(255, Priority::High, 0x8000);
    const auto id = reserve(queue);
    CHECK(!queue.select(All));
    CHECK(queue.commit(id, admission) == Result::Ok);
    checkIntent(entry(queue, id), admission);
    CHECK(queue.diagnostics().occupancy == 1 && queue.diagnostics().ordinaryReservations == 0);
    drain(queue);
}

void invalidExecutionAdmission() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto id = reserve(queue);
    auto withPayload = intent();
    withPayload.payload = token(81);
    auto withResponse = intent();
    withResponse.responseIndex = 0;
    auto replaceable = intent();
    replaceable.replaceable = true;
    for (const auto& invalid : {withPayload, intent(42, Priority::Normal, 0),
                                 intent(42, Priority::Normal, 0x8001),
                                 withResponse, replaceable, intent(0)}) {
        CHECK(queue.commit(id, invalid) == Result::InvalidEvent);
        QueueEntry value;
        CHECK(!queue.inspect(id.slot(), value) && !queue.select(All));
        CHECK(queue.diagnostics().occupancy == 1 && queue.diagnostics().ordinaryReservations == 1);
    }
    CHECK(queue.diagnostics().admissionRejections == 6);
    CHECK(queue.commit(id, intent()) == Result::Ok);
    checkIntent(entry(queue, id), intent());
    drain(queue);
}

void executionArbitration() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto first = enqueue(queue, intent(1));
    const auto notice = enqueue(queue, notification(2));
    const auto req = enqueue(queue, request());
    const auto second = enqueue(queue, intent(3));
    const auto high = enqueue(queue, intent(4, Priority::High));
    selected(queue, first, All & ~bit(high));
    selected(queue, high);
    CHECK(handover(queue, high, 0x8000).removed);
    selected(queue, first);
    CHECK(handover(queue, first, 0x8000).removed);
    selected(queue, notice);
    CHECK(handover(queue, notice, 1).removed);
    selected(queue, req);
    CHECK(handover(queue, req, 0).removed);
    selected(queue, second);
    drain(queue);
}

void executionBypass() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto low = enqueue(queue, intent(1, Priority::Low));
    const auto blocked = enqueue(queue, intent(2, Priority::Low));
    const auto carrier = enqueue(queue, notification(3, Priority::High, 15));
    selected(queue, carrier, All & ~bit(blocked));
    selected(queue, blocked, bit(blocked));
    CHECK(!handover(queue, carrier, 1, true, All & ~bit(blocked), All).removed);
    CHECK(!handover(queue, carrier, 2, true, All, All & ~bit(blocked)).removed);
    CHECK(entry(queue, blocked).bypassCount == 0 && entry(queue, low).bypassCount == 2);
    CHECK(!handover(queue, carrier, 4, true, All & ~bit(blocked)).removed);
    CHECK(entry(queue, low).bypassCount == 3 && entry(queue, blocked).bypassCount == 0);
    selected(queue, low);
    selected(queue, carrier, All & ~bit(low) & ~bit(blocked));
    drain(queue);
}

void executionDelivery() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto id = enqueue(queue, intent(12, Priority::Normal, 4));
    Queue::Handover ticket;
    Queue::Delivery delivery;
    CHECK(queue.beginHandover(id, 4, All, ticket) == Result::Ok);
    CHECK(entry(queue, id).pendingSubscribers == 4 && entry(queue, id).has(Flag::HandoverPending));
    CHECK(!queue.select(All));
    CHECK(queue.finishHandover(ticket, true, All, delivery) == Result::Ok);
    CHECK(delivery.removed && !delivery.payload);
    QueueEntry value;
    CHECK(!queue.inspect(id.slot(), value) && queue.diagnostics().occupancy == 0);
    drain(queue);
}

void executionRetry() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto admission = intent(1, Priority::High, 0x8000);
    const auto id = enqueue(queue, admission);
    const auto low = enqueue(queue, notification(2, Priority::Low));
    Queue::Handover ticket;
    for (const uint16_t invalid : {0, 1, 0x8001}) {
        CHECK(queue.beginHandover(id, invalid, All, ticket) == Result::InvalidEvent);
        const auto value = entry(queue, id);
        checkIntent(value, admission);
        CHECK(!value.has(Flag::HandoverPending) && !value.has(Flag::DeliveryStarted));
        selected(queue, id);
    }
    CHECK(!handover(queue, id, 0x8000, false).removed);
    const auto value = entry(queue, id);
    checkIntent(value, admission);
    CHECK(!value.has(Flag::HandoverPending) && !value.has(Flag::DeliveryStarted));
    CHECK(entry(queue, low).bypassCount == 0);
    CHECK(handover(queue, id, 0x8000).removed);
    CHECK(entry(queue, low).bypassCount == 1);
    drain(queue);
}

void executionCancellation() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto req = enqueue(queue, request());
    const auto notice = enqueue(queue, notification());
    const auto id = enqueue(queue, intent(5, Priority::High));
    const auto reserved = reserve(queue);
    QueueEntry removed;
    removed.topic = 255;
    CHECK(queue.cancelExecutionIntent(req, removed) == Result::Protected);
    CHECK(queue.cancelExecutionIntent(notice, removed) == Result::Protected);
    CHECK(queue.cancelExecutionIntent(reserved, removed) == Result::InvalidState);
    CHECK(queue.cancelRequest(id, removed) == Result::Protected);
    Queue::Handover ticket;
    Queue::Delivery delivery;
    CHECK(queue.beginHandover(id, 0x8000, All, ticket) == Result::Ok);
    CHECK(queue.cancelExecutionIntent(id, removed) == Result::InvalidState);
    CHECK(removed.topic == 255 && queue.diagnostics().cancellations == 0 && queue.diagnostics().occupancy == 4);
    CHECK(queue.finishHandover(ticket, false, All, delivery) == Result::Ok);
    CHECK(queue.cancelExecutionIntent(id, removed) == Result::Ok);
    checkIntent(removed, intent(5, Priority::High));
    CHECK(queue.diagnostics().cancellations == 1 && queue.diagnostics().occupancy == 3);
    const auto reused = enqueue(queue, intent());
    CHECK(reused.slot() == id.slot());
    CHECK(queue.cancelExecutionIntent(id, removed) == Result::InvalidId);
    CHECK(removed.topic == 5 && queue.diagnostics().cancellations == 1);
    checkIntent(entry(queue, reused), intent());
    CHECK(queue.rollback(reserved) == Result::Ok);
    drain(queue);
}

void executionProtection() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    const auto admission = intent(1, Priority::Low);
    const auto id = enqueue(queue, admission);
    const auto notice = enqueue(queue, notification(1, Priority::Low, 1, token(91)));
    const auto lifecycle = reserve(queue, Class::Lifecycle);
    PayloadHandle displaced = token(92);
    CHECK(queue.replace(id, notification(), displaced) == Result::Protected);
    CHECK(queue.replace(notice, admission, displaced) == Result::InvalidEvent);
    CHECK(queue.evict(id, Priority::High, displaced) == Result::Protected);
    CHECK(queue.commit(lifecycle, admission) == Result::InvalidEvent);
    CHECK(displaced == token(92) && entry(queue, notice).payload == token(91));
    checkIntent(entry(queue, id), admission);
    CHECK(queue.diagnostics().occupancy == 3 && queue.diagnostics().lifecycleReservations == 1);
    CHECK(queue.diagnostics().replacements == 0 && queue.diagnostics().evictions == 0);
    CHECK(queue.commit(lifecycle, request(7)) == Result::Ok);
    CHECK(entry(queue, lifecycle).has(Flag::Lifecycle));
    drain(queue);
}

void orderEmpty() {
    DeliveryOrder order;
    CHECK(order.count() == 0);
    CHECK(!order.contains(0) && !order.contains(71) && !order.contains(255));
    CHECK(order.at(0) == DeliveryOrder::InvalidIdentifier);
    CHECK(order.at(72) == DeliveryOrder::InvalidIdentifier);
    CHECK(order.at(255) == DeliveryOrder::InvalidIdentifier);
    CHECK(!order.remove(0) && order.count() == 0);
}

void orderAppend() {
    DeliveryOrder order;
    CHECK(order.append(63) && order.append(64) && order.append(0) && order.append(71));
    CHECK(order.count() == 4);
    CHECK(order.contains(63) && order.contains(64) && order.contains(0) && order.contains(71));
    CHECK(!order.contains(70));
    CHECK(order.at(0) == 63 && order.at(1) == 64 && order.at(2) == 0 && order.at(3) == 71);
    CHECK(order.at(4) == DeliveryOrder::InvalidIdentifier);
}

void orderReject() {
    DeliveryOrder order;
    CHECK(order.append(4) && order.append(66));
    CHECK(!order.append(4) && !order.append(66));
    CHECK(!order.append(72) && !order.append(254) && !order.append(255));
    CHECK(!order.remove(65) && !order.remove(72) && !order.remove(255));
    CHECK(order.count() == 2 && order.at(0) == 4 && order.at(1) == 66);
}

void orderRemoval() {
    DeliveryOrder order;
    for (const uint8_t id : {9, 65, 5, 71}) {
        CHECK(order.append(id));
    }
    CHECK(order.remove(65));
    CHECK(!order.contains(65) && order.count() == 3);
    CHECK(order.at(0) == 9 && order.at(1) == 5 && order.at(2) == 71);
    CHECK(order.remove(9) && order.remove(71));
    CHECK(order.count() == 1 && order.at(0) == 5);
    CHECK(order.append(65) && order.at(1) == 65);
    CHECK(order.remove(5) && order.remove(65) && order.count() == 0);
}

void orderCapacity() {
    DeliveryOrder order;
    for (uint8_t id = 0; id < 72; ++id) {
        CHECK(order.append(id));
    }
    CHECK(order.count() == 72 && !order.append(71) && !order.append(72));
    for (uint8_t id = 0; id < 72; ++id) {
        CHECK(order.at(id) == id && order.contains(id));
    }
    for (uint8_t id = 0; id < 72; ++id) {
        CHECK(order.at(0) == id && order.remove(id));
    }
    CHECK(order.count() == 0 && order.append(71) && order.remove(71));
}

void sharedOrdering() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    auto& order = fixture.order;
    CHECK(order.append(64));
    const auto first = enqueue(queue, notification(1, Priority::Normal, 3));
    CHECK(order.append(71));
    const auto second = enqueue(queue, request());
    CHECK(order.count() == 4 && order.at(0) == 64 && order.at(1) == first.slot() &&
          order.at(2) == 71 && order.at(3) == second.slot());
    selected(queue, first);
    CHECK(!handover(queue, first, 1).removed);
    CHECK(order.count() == 4 && order.at(1) == first.slot());
    CHECK(handover(queue, first, 2).removed);
    CHECK(order.count() == 3 && order.at(0) == 64 && order.at(1) == 71 && order.at(2) == second.slot());
    QueueEntry removed;
    CHECK(queue.cancelRequest(second, removed) == Result::Ok);
    CHECK(order.count() == 2 && order.at(0) == 64 && order.at(1) == 71);
    CHECK(!queue.select(All));
    drain(queue);
}

void admissionTimestamp() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    auto admission = notification(7);
    admission.admittedMs = 0xFFFFFFF0u;
    const auto original = enqueue(queue, admission);
    const auto second = enqueue(queue, notification(8));
    CHECK(entry(queue, original).admittedMs == admission.admittedMs);
    CHECK(entry(queue, second).admittedMs == 0);
    auto update = admission;
    update.admittedMs = 12;
    update.payload = token(101);
    PayloadHandle displaced;
    CHECK(queue.replace(original, update, displaced) == Result::Ok);
    QueueEntry value;
    const auto renewed = queue.inspect(original.slot(), value);
    CHECK(renewed && value.admittedMs == admission.admittedMs && value.payload == update.payload);
    CHECK(fixture.order.at(0) == original.slot() && fixture.order.at(1) == second.slot());
    drain(queue);
}

void sharedGeneration() {
    constexpr auto maximum = std::numeric_limits<uint64_t>::max();
    QueueFixture fixture(maximum - 3);
    auto& queue = fixture.queue;
    const auto id = reserve(queue);
    CHECK(fixture.generation == maximum - 2);
    CHECK(queue.commit(id, notification()) == Result::Ok && fixture.generation == maximum - 2);

    // Advance the shared state as a response admitted by the eventual scheduler would.
    ++fixture.generation;
    auto replacement = notification(1, Priority::Normal, 1, token(102));
    PayloadHandle displaced;
    CHECK(queue.replace(id, replacement, displaced) == Result::Ok && fixture.generation == maximum);
    CHECK(queue.evict(id, Priority::High, displaced) == Result::InvalidId);
    QueueEntry value;
    const auto renewed = queue.inspect(id.slot(), value);
    CHECK(renewed && value.payload == replacement.payload);

    Id rejected;
    const auto stats = queue.diagnostics();
    CHECK(queue.reserve(Class::Ordinary, rejected) == Result::GenerationExhausted && !rejected);
    CHECK(queue.reserve(Class::Lifecycle, rejected) == Result::GenerationExhausted && !rejected);
    displaced = token(103);
    CHECK(queue.replace(renewed, notification(), displaced) == Result::GenerationExhausted);
    CHECK(fixture.generation == maximum && displaced == token(103));
    CHECK(queue.diagnostics().admissionRejections == stats.admissionRejections + 3);
    CHECK(queue.diagnostics().occupancy == 1 && queue.diagnostics().replacements == stats.replacements);
    CHECK(fixture.order.count() == 1 && entry(queue, renewed).payload == replacement.payload);
    CHECK(handover(queue, renewed, 1).removed);
    drain(queue);
}

void checkDiagnostics(const Queue& queue, const Queue::Diagnostics& before, uint32_t rejectionDelta) {
    const auto current = queue.diagnostics();
    CHECK(current.occupancy == before.occupancy && current.peakOccupancy == before.peakOccupancy);
    CHECK(current.ordinaryReservations == before.ordinaryReservations &&
          current.lifecycleReservations == before.lifecycleReservations);
    CHECK(current.replacements == before.replacements && current.evictions == before.evictions &&
          current.cancellations == before.cancellations);
    CHECK(current.admissionRejections == before.admissionRejections + rejectionDelta);
}

void orderingFailures() {
    QueueFixture fixture;
    auto& queue = fixture.queue;
    auto& order = fixture.order;
    const auto reserved = reserve(queue);
    const auto generation = fixture.generation;
    auto admission = notification(1, Priority::Low, 1, token(104));
    admission.admittedMs = 51;

    // Simulate an order inconsistency through the externally owned dependency.
    CHECK(order.append(reserved.slot()));
    auto before = queue.diagnostics();
    CHECK(queue.commit(reserved, admission) == Result::InvalidState);
    checkDiagnostics(queue, before, 1);
    QueueEntry value;
    CHECK(!queue.inspect(reserved.slot(), value) && !queue.select(All));
    CHECK(fixture.generation == generation && order.count() == 1 && order.at(0) == reserved.slot());
    CHECK(order.remove(reserved.slot()) && queue.commit(reserved, admission) == Result::Ok);

    CHECK(order.remove(reserved.slot()));
    before = queue.diagnostics();
    auto displaced = token(105);
    CHECK(queue.evict(reserved, Priority::High, displaced) == Result::InvalidState);
    checkDiagnostics(queue, before, 1);
    CHECK(displaced == token(105) && entry(queue, reserved).payload == admission.payload);
    CHECK(entry(queue, reserved).admittedMs == admission.admittedMs && order.count() == 0);
    CHECK(order.append(reserved.slot()));

    Queue::Handover ticket;
    CHECK(queue.beginHandover(reserved, 1, All, ticket) == Result::Ok);
    CHECK(order.remove(reserved.slot()));
    before = queue.diagnostics();
    Queue::Delivery delivery;
    delivery.payload = token(106);
    CHECK(queue.finishHandover(ticket, true, All, delivery) == Result::InvalidState);
    checkDiagnostics(queue, before, 0);
    CHECK(!delivery.removed && delivery.payload == token(106));
    value = entry(queue, reserved);
    CHECK(value.has(Flag::HandoverPending) && !value.has(Flag::DeliveryStarted) &&
          value.pendingSubscribers == 1 && value.payload == admission.payload);
    CHECK(order.append(reserved.slot()));
    CHECK(queue.finishHandover(ticket, true, All, delivery) == Result::Ok);
    CHECK(delivery.removed && delivery.payload == admission.payload);
    CHECK(queue.finishHandover(ticket, true, All, delivery) == Result::InvalidId);

    const auto req = enqueue(queue, request(6, token(107)));
    CHECK(order.remove(req.slot()));
    before = queue.diagnostics();
    QueueEntry removed;
    removed.topic = 255;
    CHECK(queue.cancelRequest(req, removed) == Result::InvalidState && removed.topic == 255);
    checkDiagnostics(queue, before, 0);
    CHECK(entry(queue, req).payload == token(107) && entry(queue, req).responseIndex == 6);
    CHECK(order.append(req.slot()));
    CHECK(queue.cancelRequest(req, removed) == Result::Ok && removed.payload == token(107));
    CHECK(order.count() == 0);
    drain(queue);
}
} // namespace

int main() {
    const struct { const char* id; void (*run)(); } tests[] = {
        {"EQ-01", empty}, {"EQ-02", transactions}, {"EQ-03", fifo},
        {"EQ-04", ordinaryCapacity}, {"EQ-05", lifecycleCapacity}, {"EQ-06", invalid},
        {"EQ-07", priority}, {"EQ-08", bypasses}, {"EQ-09", replacement},
        {"EQ-10", eviction}, {"EQ-11", subscribers}, {"EQ-12", abortHandover},
        {"EQ-13", cancellation}, {"EQ-14", watermark}, {"EQ-15", identity},
        {"EQ-16", randomized},
        {"EQ-17", executionAdmission}, {"EQ-18", invalidExecutionAdmission},
        {"EQ-19", executionArbitration}, {"EQ-20", executionBypass},
        {"EQ-21", executionDelivery}, {"EQ-22", executionRetry},
        {"EQ-23", executionCancellation}, {"EQ-24", executionProtection},
        {"DO-01", orderEmpty}, {"DO-02", orderAppend}, {"DO-03", orderReject},
        {"DO-04", orderRemoval}, {"DO-05", orderCapacity},
        {"EQ-25", sharedOrdering}, {"EQ-26", admissionTimestamp},
        {"EQ-27", sharedGeneration}, {"EQ-28", orderingFailures}
    };
    bool failed = false;
    for (const auto& test : tests) {
        try {
            test.run();
            std::cout << test.id << " PASS\n";
        } catch (const std::exception& error) {
            failed = true;
            std::cout << test.id << " FAIL " << error.what() << '\n';
        }
    }
    return failed ? 1 : 0;
}
