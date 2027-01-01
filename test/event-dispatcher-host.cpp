#include "src/events/EventDispatcher.h"

#include <array>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>

// Link-only dependency of the legacy dispatcher, which this suite never runs.
bool EventQueue::receive(Event&, TickType_t)
{
    std::abort();
}

class NotificationContext {};
class RequestContext {};
class ResponseContext {};
struct tskTaskControlBlock {};

namespace {
using Dispatcher = SchedulerEventDispatcher;
using Listener = SchedulerEventListener;
constexpr auto Invalid = Dispatcher::InvalidConsumer;
static_assert(!std::is_copy_constructible<Dispatcher>::value &&
              !std::is_copy_assignable<Dispatcher>::value, "dispatcher indices are instance-local");
static_assert(std::has_virtual_destructor<Listener>::value, "listener destruction is virtual");

#define CHECK(condition) do { if (!(condition)) { \
    throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #condition); \
} } while (false)

struct Fixture {
    Dispatcher dispatcher;
    std::array<Listener, Dispatcher::MaxConsumers + 1> listeners;
    std::array<tskTaskControlBlock, Dispatcher::MaxConsumers + 1> tasks;

    uint8_t add(size_t index) {
        const auto consumer = dispatcher.registerConsumer(listeners[index], &tasks[index]);
        CHECK(consumer != Invalid);
        return consumer;
    }
};

struct Snapshot {
    explicit Snapshot(const Dispatcher& dispatcher) : frozen(dispatcher.registrationFrozen()) {
        for (size_t topic = 0; topic < notifications.size(); ++topic) {
            notifications[topic] = dispatcher.notificationSubscribers(static_cast<uint8_t>(topic));
            requests[topic] = dispatcher.requestConsumer(static_cast<uint8_t>(topic));
        }
        for (size_t i = 0; i < consumers.size(); ++i) {
            const auto* entry = dispatcher.consumer(static_cast<uint8_t>(i));
            if (entry) {
                consumers[i] = *entry;
            }
        }
    }

    void check(const Dispatcher& dispatcher) const {
        const Snapshot actual(dispatcher);
        CHECK(actual.frozen == frozen && actual.notifications == notifications && actual.requests == requests);
        for (size_t i = 0; i < consumers.size(); ++i) {
            CHECK(actual.consumers[i].listener == consumers[i].listener);
            CHECK(actual.consumers[i].task == consumers[i].task);
        }
    }

    bool frozen;
    std::array<uint16_t, Dispatcher::TopicSlots> notifications{};
    std::array<uint8_t, Dispatcher::TopicSlots> requests{};
    std::array<Dispatcher::ConsumerEntry, Dispatcher::MaxConsumers> consumers{};
};

void initial() {
    Fixture f;
    CHECK(!f.dispatcher.registrationFrozen());
    for (unsigned i = 0; i <= 255; ++i) {
        const auto index = static_cast<uint8_t>(i);
        CHECK(f.dispatcher.consumer(index) == nullptr && f.dispatcher.subscriberBit(index) == 0);
        CHECK(f.dispatcher.notificationSubscribers(index) == 0 && f.dispatcher.requestConsumer(index) == Invalid);
    }
}

void registeredIndices() {
    Fixture f;
    CHECK(f.add(7) == 0);
    const auto* first = f.dispatcher.consumer(0);
    CHECK(first && first->listener == &f.listeners[7] && first->task == &f.tasks[7]);
    CHECK(f.add(2) == 1 && f.add(4) == 2);
    CHECK(f.dispatcher.consumer(0) == first);
    CHECK(f.dispatcher.consumer(1)->listener == &f.listeners[2]);
    CHECK(f.dispatcher.consumer(2)->listener == &f.listeners[4]);
}

void duplicateConsumers() {
    Fixture f;
    const auto index = f.add(0);
    CHECK(f.dispatcher.subscribeNotification(5, index));
    const Snapshot before(f.dispatcher);
    CHECK(f.dispatcher.registerConsumer(f.listeners[0], &f.tasks[0]) == index);
    CHECK(f.dispatcher.registerConsumer(f.listeners[0], &f.tasks[1]) == Invalid);
    before.check(f.dispatcher);
    CHECK(f.add(1) == 1);
}

void consumerCapacity() {
    Fixture f;
    for (size_t i = 0; i < Dispatcher::MaxConsumers; ++i) {
        CHECK(f.add(i) == i);
    }
    const Snapshot before(f.dispatcher);
    CHECK(f.dispatcher.registerConsumer(f.listeners.back(), &f.tasks.back()) == Invalid);
    CHECK(f.dispatcher.registerConsumer(f.listeners[15], &f.tasks[15]) == 15);
    before.check(f.dispatcher);
}

void invalidConsumers() {
    Fixture f;
    f.add(0);
    CHECK(f.dispatcher.registerRequestConsumer(6, 0));
    const Snapshot before(f.dispatcher);
    CHECK(f.dispatcher.registerConsumer(f.listeners[1], nullptr) == Invalid);
    CHECK(f.dispatcher.registerConsumer(f.listeners[0], nullptr) == Invalid);
    for (const uint8_t index : {1, 15, 16, 254, 255}) {
        CHECK(f.dispatcher.consumer(index) == nullptr && f.dispatcher.subscriberBit(index) == 0);
        CHECK(!f.dispatcher.subscribeNotification(6, index));
        CHECK(!f.dispatcher.registerRequestConsumer(6, index));
    }
    before.check(f.dispatcher);
    CHECK(f.add(1) == 1);
}

void subscriberBits() {
    Fixture f;
    uint16_t all = 0;
    for (size_t i = 0; i < Dispatcher::MaxConsumers; ++i) {
        const auto index = f.add(i);
        const auto bit = f.dispatcher.subscriberBit(index);
        CHECK(bit == (uint16_t{1} << i) && (all & bit) == 0);
        all |= bit;
        CHECK(f.dispatcher.subscribeNotification(63, index));
    }
    CHECK(f.dispatcher.subscriberBit(15) == 0x8000);
    CHECK(all == 0xFFFF && f.dispatcher.notificationSubscribers(63) == all);
}

void notificationFanout() {
    Fixture f;
    const auto first = f.add(0);
    const auto second = f.add(1);
    const auto third = f.add(2);
    CHECK(f.dispatcher.subscribeNotification(9, first));
    CHECK(f.dispatcher.subscribeNotification(9, third));
    CHECK(f.dispatcher.subscribeNotification(10, second));
    CHECK(f.dispatcher.notificationSubscribers(9) == 0x0005);
    CHECK(f.dispatcher.notificationSubscribers(10) == 0x0002);
    CHECK(f.dispatcher.notificationSubscribers(11) == 0 && f.dispatcher.requestConsumer(9) == Invalid);
}

void duplicateNotifications() {
    Fixture f;
    const auto index = f.add(0);
    CHECK(f.dispatcher.subscribeNotification(1, index));
    const Snapshot before(f.dispatcher);
    CHECK(f.dispatcher.subscribeNotification(1, index));
    CHECK(f.dispatcher.subscribeNotification(1, index));
    before.check(f.dispatcher);
}

void requestRouting() {
    Fixture f;
    const auto first = f.add(0);
    const auto second = f.add(1);
    CHECK(f.dispatcher.registerRequestConsumer(7, first));
    CHECK(f.dispatcher.registerRequestConsumer(8, second));
    CHECK(f.dispatcher.subscribeNotification(7, second));
    CHECK(f.dispatcher.requestConsumer(7) == first && f.dispatcher.requestConsumer(8) == second);
    CHECK(f.dispatcher.notificationSubscribers(7) == 0x0002);
    const Snapshot before(f.dispatcher);
    CHECK(f.dispatcher.registerRequestConsumer(7, first));
    CHECK(!f.dispatcher.registerRequestConsumer(7, second));
    before.check(f.dispatcher);
}

void topicBoundaries() {
    Fixture f;
    const auto index = f.add(0);
    for (const uint8_t topic : {1, 63}) {
        CHECK(f.dispatcher.subscribeNotification(topic, index));
        CHECK(f.dispatcher.registerRequestConsumer(topic, index));
        CHECK(f.dispatcher.notificationSubscribers(topic) == 1 && f.dispatcher.requestConsumer(topic) == index);
    }
    const Snapshot before(f.dispatcher);
    for (const uint8_t topic : {0, 64, 255}) {
        CHECK(!f.dispatcher.subscribeNotification(topic, index));
        CHECK(!f.dispatcher.registerRequestConsumer(topic, index));
        CHECK(f.dispatcher.notificationSubscribers(topic) == 0 && f.dispatcher.requestConsumer(topic) == Invalid);
    }
    before.check(f.dispatcher);
}

void freeze() {
    Fixture f;
    const auto first = f.add(0);
    const auto second = f.add(1);
    CHECK(f.dispatcher.subscribeNotification(3, first));
    CHECK(f.dispatcher.registerRequestConsumer(3, second));
    const Snapshot thawed(f.dispatcher);
    f.dispatcher.freezeRegistration();
    CHECK(f.dispatcher.registrationFrozen());
    const Snapshot frozen(f.dispatcher);
    CHECK(frozen.notifications == thawed.notifications && frozen.requests == thawed.requests);
    CHECK(f.dispatcher.registerConsumer(f.listeners[2], &f.tasks[2]) == Invalid);
    CHECK(f.dispatcher.registerConsumer(f.listeners[0], &f.tasks[0]) == Invalid);
    CHECK(!f.dispatcher.subscribeNotification(3, first));
    CHECK(!f.dispatcher.subscribeNotification(3, second));
    CHECK(!f.dispatcher.subscribeNotification(4, first));
    CHECK(!f.dispatcher.registerRequestConsumer(3, second));
    CHECK(!f.dispatcher.registerRequestConsumer(3, first));
    CHECK(!f.dispatcher.registerRequestConsumer(4, first));
    f.dispatcher.freezeRegistration();
    frozen.check(f.dispatcher);
}

void sharedTask() {
    Fixture f;
    const auto first = f.add(0);
    const auto second = f.dispatcher.registerConsumer(f.listeners[1], &f.tasks[0]);
    CHECK(second == 1);
    CHECK(f.dispatcher.consumer(first)->task == f.dispatcher.consumer(second)->task);
    CHECK(f.dispatcher.consumer(first)->listener != f.dispatcher.consumer(second)->listener);
    CHECK(f.dispatcher.subscribeNotification(1, first) && f.dispatcher.subscribeNotification(1, second));
    CHECK(f.dispatcher.notificationSubscribers(1) == 3);
}

void defaultHandlers() {
    struct Inherited final : Listener {
        explicit Inherited(bool& destroyed) : destroyed(destroyed) {}
        ~Inherited() override { destroyed = true; }
        bool& destroyed;
    };
    bool destroyed = false;
    std::unique_ptr<Listener> listener = std::make_unique<Inherited>(destroyed);
    NotificationContext notification;
    RequestContext request;
    ResponseContext response;
    listener->onNotification(notification);
    listener->onRequest(request);
    listener->onResponse(response);
    CHECK(!destroyed);
    listener.reset();
    CHECK(destroyed);
}

void independent() {
    Fixture first, second;
    CHECK(first.add(0) == 0 && second.add(1) == 0);
    CHECK(first.dispatcher.consumer(0)->listener != second.dispatcher.consumer(0)->listener);
    CHECK(first.dispatcher.subscribeNotification(1, 0));
    CHECK(second.dispatcher.registerRequestConsumer(1, 0));
    first.dispatcher.freezeRegistration();
    const Snapshot before(first.dispatcher);
    CHECK(!second.dispatcher.registrationFrozen());
    CHECK(first.dispatcher.requestConsumer(1) == Invalid && second.dispatcher.notificationSubscribers(1) == 0);
    CHECK(second.add(0) == 1);
    CHECK(second.dispatcher.subscribeNotification(1, 1) && second.dispatcher.notificationSubscribers(1) == 2);
    before.check(first.dispatcher);
}
} // namespace

int main() {
    const struct { const char* id; void (*run)(); } tests[] = {
        {"ED-01", initial}, {"ED-02", registeredIndices}, {"ED-03", duplicateConsumers},
        {"ED-04", consumerCapacity}, {"ED-05", invalidConsumers}, {"ED-06", subscriberBits},
        {"ED-07", notificationFanout}, {"ED-08", duplicateNotifications}, {"ED-09", requestRouting},
        {"ED-10", topicBoundaries}, {"ED-11", freeze}, {"ED-12", sharedTask},
        {"ED-13", defaultHandlers}, {"ED-14", independent}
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
