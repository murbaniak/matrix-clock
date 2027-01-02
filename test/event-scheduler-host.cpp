#include "src/core/FixedPoolBackend.h"
#include "src/events/DeliveryContexts.h"
#include "src/events/EventScheduler.h"

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <future>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <map>
#include <mutex>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

struct EventSchedulerHostTestAccess
{
    using Handover = EventScheduler::CandidateHandover;

    static bool beginNotificationHandover(EventScheduler& scheduler, TaskHandle_t task, Handover& handover) {
        const std::lock_guard<EventScheduler::MetadataMutex> lock(scheduler._metadataMutex);
        const auto consumers = scheduler.consumerMaskLocked();
        const bool permitAvailable = scheduler._execution.available();
        const auto winner = scheduler.selectCandidateLocked(consumers, permitAvailable);
        return winner.queueId && winner.type == QueueEventType::Notification &&
               scheduler.beginHandoverLocked(task, winner, consumers, permitAvailable, handover);
    }

    static bool abortNotificationHandover(EventScheduler& scheduler, Handover& handover) {
        const std::lock_guard<EventScheduler::MetadataMutex> lock(scheduler._metadataMutex);
        SchedulerEventQueue::Delivery delivery;
        return scheduler.finishHandoverLocked(handover, false, delivery);
    }

    static void initializeGeneration(EventScheduler& scheduler, uint64_t generation) {
        const std::lock_guard<EventScheduler::MetadataMutex> lock(scheduler._metadataMutex);
        if (generation == 0 || scheduler._generation != 0 ||
            scheduler._lastCorrelation != EventSchedulerTypes::InvalidCorrelation ||
            scheduler._queue.diagnostics().occupancy != 0 || scheduler._deliveryOrder.count() != 0 ||
            scheduler._stagedOrdinary != 0 || scheduler._activeOrdinary != 0 ||
            scheduler._activeLifecycle != 0 || scheduler._cancellationCleanup != 0 ||
            scheduler._lifecycleState != EventSchedulerTypes::LifecycleState::Running ||
            !scheduler._execution.available()) {
            throw std::logic_error("generation initialization requires a fresh idle scheduler");
        }
        for (const auto& response : scheduler._responses) {
            if (response.state != EventSchedulerTypes::ResponseState::Free || response.generation != 0) {
                throw std::logic_error("generation initialization requires untouched response records");
            }
        }
        scheduler._generation = generation;
    }

    static uint64_t generation(const EventScheduler& scheduler) {
        const std::lock_guard<EventScheduler::MetadataMutex> lock(scheduler._metadataMutex);
        return scheduler._generation;
    }
};

namespace {
using Task = tskTaskControlBlock;
using Consumer = EventScheduler::ConsumerId;
using Topic = EventScheduler::TopicId;
constexpr auto Wait = std::chrono::milliseconds(2000);

class CheckFailure : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

#define CHECK(condition) do { if (!(condition)) { \
    throw CheckFailure(std::string("line ") + std::to_string(__LINE__) + ": " #condition); \
} } while (false)

class TaskScope
{
public:
    explicit TaskScope(Task& task) : previous_(xTaskGetCurrentTaskHandle()) {
        HostFreeRTOS::currentTask = &task;
    }
    ~TaskScope() { HostFreeRTOS::currentTask = previous_; }
    TaskScope(const TaskScope&) = delete;
    TaskScope& operator=(const TaskScope&) = delete;

private:
    TaskHandle_t previous_;
};

class Gate
{
public:
    void open() {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            open_ = true;
        }
        changed_.notify_all();
    }

    void wait() {
        CHECK(waitForOpen());
    }

    bool waitForOpen() {
        std::unique_lock<std::mutex> lock(mutex_);
        return changed_.wait_for(lock, Wait, [this] { return open_; });
    }

private:
    std::mutex mutex_;
    std::condition_variable changed_;
    bool open_ = false;
};

template<class Work>
auto runTask(Task& task, Work work) {
    return std::async(std::launch::async, [&task, work = std::move(work)]() mutable {
        TaskScope current(task);
        return work();
    });
}

template<class T>
decltype(auto) await(std::future<T>& result) {
    CHECK(result.wait_for(Wait) == std::future_status::ready);
    return result.get();
}

class TestListener final : public SchedulerEventListener
{
public:
    std::function<void(const NotificationContext&)> notification;
    std::function<void(RequestContext&)> request;
    std::function<void(ResponseContext&)> response;

    void onNotification(const NotificationContext& context) override {
        if (notification) {
            notification(context);
        }
    }
    void onRequest(RequestContext& context) override {
        if (request) {
            try {
                request(context);
            } catch (const CheckFailure&) {
                const std::lock_guard<std::mutex> lock(assertionMutex_);
                requestAssertion_ = std::current_exception();
                throw;
            }
        }
    }
    void onResponse(ResponseContext& context) override {
        if (response) {
            response(context);
        }
    }

    void rethrowRequestAssertion() const {
        std::exception_ptr error;
        {
            const std::lock_guard<std::mutex> lock(assertionMutex_);
            error = requestAssertion_;
        }
        if (error) {
            std::rethrow_exception(error);
        }
    }

private:
    mutable std::mutex assertionMutex_;
    std::exception_ptr requestAssertion_;
};

struct TestPayload {
    uint32_t value;
};

struct PayloadLifetime {
    std::atomic<unsigned> constructed{0};
    std::atomic<unsigned> destroyed{0};
};

struct TrackedPayload {
    TrackedPayload(PayloadLifetime& lifetime, uint32_t value) noexcept : lifetime(lifetime), value(value) {
        ++lifetime.constructed;
    }
    ~TrackedPayload() { ++lifetime.destroyed; }
    TrackedPayload(const TrackedPayload&) = delete;
    TrackedPayload& operator=(const TrackedPayload&) = delete;

    PayloadLifetime& lifetime;
    uint32_t value;
};

template<class Backend>
struct SchedulerFixture
{
    Backend backend;
    PayloadManager payloads{backend};
    std::array<Task, 4> tasks;
    std::array<TestListener, 8> listeners;
    PayloadLifetime lifetime;
    EventScheduler scheduler{payloads};
    const size_t initialLargestBlock = backend.statistics().largestAllocatableBlock;

    Consumer addConsumer(size_t listenerIndex, size_t taskIndex) {
        const auto consumer = scheduler.registerConsumer(listeners.at(listenerIndex), &tasks.at(taskIndex));
        CHECK(consumer != EventSchedulerTypes::InvalidConsumer);
        return consumer;
    }

    void notification(Topic topic, const EventScheduler::NotificationPolicy& policy,
                      std::initializer_list<Consumer> consumers) {
        CHECK(scheduler.registerNotificationPolicy(topic, policy));
        for (const auto consumer : consumers) {
            CHECK(scheduler.subscribeNotification(consumer, topic));
        }
    }

    void request(Topic topic, const EventScheduler::RequestPolicy& policy, Consumer consumer) {
        CHECK(scheduler.registerRequestPolicy(topic, policy));
        CHECK(scheduler.registerRequestConsumer(consumer, topic));
    }

    void freeze() { CHECK(scheduler.freezeRegistration()); }

    size_t dispatch(size_t taskIndex, Consumer consumer) {
        TaskScope scope(tasks.at(taskIndex));
        const auto delivered = scheduler.dispatchPending(consumer);
        for (const auto& listener : listeners) {
            listener.rethrowRequestAssertion();
        }
        return delivered;
    }

    EventScheduler::ExecutionResult requestExecution(size_t taskIndex, Consumer consumer, uint8_t operation,
                                                     QueuePriority priority = QueuePriority::Normal) {
        TaskScope scope(tasks.at(taskIndex));
        return scheduler.requestExecution(consumer, operation, priority);
    }

    EventScheduler::ExecutionLease acquire(size_t taskIndex, EventScheduler::ExecutionIntentToken token) {
        TaskScope scope(tasks.at(taskIndex));
        return scheduler.tryAcquireExecution(token);
    }

    void checkRecovered() const {
        const auto state = scheduler.diagnostics();
        CHECK(!state.queue.occupancy && !state.queue.ordinaryReservations && !state.queue.lifecycleReservations);
        CHECK(state.freeResponses == ResponseRecord::Capacity &&
              !state.reservedResponses && !state.readyResponses && !state.deliveringResponses);
        CHECK(!state.pendingExecutionIntents && state.execution.activeConsumer == EventSchedulerTypes::InvalidConsumer);
        CHECK(state.execution.activeOperation == EventSchedulerTypes::NoExecutionOperation);
        CHECK(!state.stagedOrdinaryAdmissions && !state.activeOrdinaryDeliveries &&
              !state.activeLifecycleDeliveries && !state.cancellationCleanups);
        CHECK(!state.payload.inUse && !state.payload.lifecycleInUse &&
              !state.payload.inlineStorage.inUse && !state.payload.backendStorage.inUse);
        const auto storage = backend.statistics();
        CHECK(!storage.allocatedBytes && storage.largestAllocatableBlock == initialLargestBlock);
        CHECK(lifetime.constructed.load() == lifetime.destroyed.load());
    }
};

// FixedPoolBackend has five ordinary blocks. Isolate response-record
// saturation from backend saturation in the capacity-specific cases.
class RecordCapacityBackend final : public PayloadAllocationBackend
{
public:
    void* allocate(size_t size, size_t alignment, PayloadCapacity capacity) noexcept override {
        ++stats_.allocationAttempts;
        const bool lifecycle = capacity == PayloadCapacity::Lifecycle;
        if (size != 0 && size <= BlockSize && alignment != 0 && alignment <= 8 &&
            (alignment & (alignment - 1)) == 0 && (lifecycle || capacity == PayloadCapacity::Ordinary)) {
            for (size_t i = lifecycle ? OrdinarySlots : 0;
                 i < (lifecycle ? blocks_.size() : OrdinarySlots); ++i) {
                if (!blocks_[i].size) {
                    blocks_[i].size = size;
                    stats_.allocatedBytes += size;
                    if (stats_.allocatedBytes > stats_.peakAllocatedBytes) {
                        stats_.peakAllocatedBytes = stats_.allocatedBytes;
                    }
                    return blocks_[i].bytes;
                }
            }
        }
        ++stats_.allocationFailures;
        return nullptr;
    }

    void deallocate(void* storage, size_t size, size_t, PayloadCapacity capacity) noexcept override {
        for (size_t i = 0; i < blocks_.size(); ++i) {
            auto& block = blocks_[i];
            const auto expected = i < OrdinarySlots ? PayloadCapacity::Ordinary : PayloadCapacity::Lifecycle;
            if (block.bytes == storage && block.size && block.size == size && capacity == expected) {
                stats_.allocatedBytes -= block.size;
                block.size = 0;
                return;
            }
        }
        std::terminate();
    }

    Statistics statistics() const noexcept override {
        auto result = stats_;
        for (const auto& block : blocks_) {
            if (!block.size) {
                result.largestAllocatableBlock = BlockSize;
                break;
            }
        }
        return result;
    }

private:
    static constexpr size_t BlockSize = 96;
    static constexpr size_t OrdinarySlots = 14;
    struct Block {
        alignas(8) unsigned char bytes[BlockSize];
        size_t size = 0;
    };
    std::array<Block, OrdinarySlots + 2> blocks_;
    Statistics stats_{};
};

using Fixture = SchedulerFixture<FixedPoolBackend>;
using CapacityFixture = SchedulerFixture<RecordCapacityBackend>;

void taskIdentity() {
    Task caller, worker;
    Gate workerReady, callerChecked;
    CHECK(xTaskGetCurrentTaskHandle() == nullptr);
    {
        TaskScope callerScope(caller);
        auto running = runTask(worker, [&] {
            CHECK(xTaskGetCurrentTaskHandle() == &worker);
            workerReady.open();
            callerChecked.wait();
            CHECK(xTaskGetCurrentTaskHandle() == &worker);
        });
        workerReady.wait();
        CHECK(xTaskGetCurrentTaskHandle() == &caller);
        callerChecked.open();
        await(running);
        CHECK(xTaskGetCurrentTaskHandle() == &caller);
    }
    CHECK(xTaskGetCurrentTaskHandle() == nullptr);
}

void notificationCounts() {
    Task task, other;
    auto post = runTask(other, [&] {
        CHECK(xTaskNotifyGive(&task) == pdTRUE);
        CHECK(xTaskNotifyGive(&task) == pdTRUE);
        CHECK(xTaskNotifyGive(&task) == pdTRUE);
        CHECK(ulTaskNotifyTake(pdTRUE, 0) == 0);
    });
    await(post);
    TaskScope current(task);
    CHECK(ulTaskNotifyTake(0, 0) == 3);
    CHECK(ulTaskNotifyTake(0, 0) == 2);
    CHECK(ulTaskNotifyTake(pdTRUE, 0) == 1);
    CHECK(ulTaskNotifyTake(0, 0) == 0);
    CHECK(xTaskNotifyGive(&task) == pdTRUE && xTaskNotifyGive(&task) == pdTRUE);
    CHECK(ulTaskNotifyTake(pdTRUE, 0) == 2);
    CHECK(ulTaskNotifyTake(pdTRUE, 0) == 0);
}

void notificationBeforeWait() {
    Task task;
    Gate running, posted;
    auto waiting = runTask(task, [&] {
        running.open();
        posted.wait();
        CHECK(ulTaskNotifyTake(pdTRUE, portMAX_DELAY) == 1);
        CHECK(ulTaskNotifyTake(pdTRUE, 0) == 0);
    });
    running.wait();
    CHECK(xTaskNotifyGive(&task) == pdTRUE);
    posted.open();
    await(waiting);
}

void initialFixture() {
    Fixture f;
    CHECK(!f.scheduler.registrationFrozen());
    CHECK(f.scheduler.lifecycleState() == EventScheduler::LifecycleState::Running);
    const auto state = f.scheduler.diagnostics();
    CHECK(state.lifecycleMode == EventScheduler::LifecycleMode::None);
    CHECK(state.lifecycleCorrelation == EventSchedulerTypes::InvalidCorrelation);
    CHECK(!state.queue.peakOccupancy && !state.execution.completedOperations);
    CHECK(!state.payload.inlineStorage.allocations && !state.payload.backendStorage.allocations);
    CHECK(f.initialLargestBlock > 0 && f.backend.statistics().allocationAttempts == 0);
    f.checkRecovered();
}

using Admission = EventScheduler::AdmissionResult;
using Completion = EventSchedulerTypes::CompletionStatus;
using EventSchedulerTypes::InvalidCorrelation;

EventScheduler::RequestPolicy requestPolicy(Topic response, QueuePriority priority = QueuePriority::Normal,
                                            uint8_t operation = 0,
                                            EventScheduler::LifecycleMode lifecycle = EventScheduler::LifecycleMode::None) {
    EventScheduler::RequestPolicy policy;
    policy.responseTopic = response;
    policy.priority = priority;
    policy.executionOperation = operation;
    policy.lifecycle = lifecycle;
    return policy;
}

void registration() {
    Fixture f;
    auto& s = f.scheduler;
    CHECK(s.publish<TestPayload>(1, TestPayload{1}) == Admission::NotReady);
    const auto early = s.request<TestPayload, TestPayload>(0, 5, TestPayload{2});
    CHECK(early.admission == Admission::NotReady && early.correlationId == InvalidCorrelation);
    CHECK(s.registerConsumer(f.listeners[0], nullptr) == EventSchedulerTypes::InvalidConsumer);
    const auto first = f.addConsumer(0, 0);
    CHECK(s.registerConsumer(f.listeners[0], &f.tasks[0]) == first);
    CHECK(s.registerConsumer(f.listeners[0], &f.tasks[1]) == EventSchedulerTypes::InvalidConsumer);
    const auto second = f.addConsumer(1, 1);
    CHECK(first == 0 && second == 1);
    CHECK(!s.subscribeNotification(255, 1) && !s.subscribeNotification(first, 0));
    CHECK(!s.registerRequestConsumer(first, 64));
    CHECK(s.subscribeNotification(first, 1) && s.subscribeNotification(first, 1));
    CHECK(!s.registerRequestConsumer(second, 1) && !s.freezeRegistration());
    CHECK(!s.registrationFrozen());
    CHECK(s.registerNotificationPolicy(1, {}) && s.registerNotificationPolicy(1, {}));
    CHECK(!s.registerNotificationPolicy(1, {QueuePriority::Normal, true}));
    CHECK(!s.registerRequestPolicy(1, requestPolicy(6)));
    CHECK(!s.registerRequestPolicy(5, requestPolicy(5)));
    CHECK(s.registerRequestPolicy(5, requestPolicy(6)) && s.registerRequestPolicy(5, requestPolicy(6)));
    CHECK(!s.registerRequestPolicy(5, requestPolicy(7)) && !s.registerNotificationPolicy(6, {}));
    CHECK(!s.freezeRegistration());
    CHECK(s.registerRequestConsumer(second, 5) && s.registerRequestConsumer(second, 5));
    CHECK(!s.registerRequestConsumer(first, 5));
    f.freeze();
    CHECK(s.registrationFrozen() && s.freezeRegistration());
    CHECK(!s.subscribeNotification(first, 1) && !s.registerRequestConsumer(second, 5));
    CHECK(!s.registerNotificationPolicy(1, {}) && !s.registerRequestPolicy(5, requestPolicy(6)));
    CHECK(s.registerConsumer(f.listeners[0], &f.tasks[0]) == EventSchedulerTypes::InvalidConsumer);
    CHECK(s.publish<TestPayload>(0, TestPayload{0}) == Admission::InvalidTopic);
    CHECK(s.publish<TestPayload>(5, TestPayload{0}) == Admission::InvalidPolicy);
    f.checkRecovered();
}

void noSubscribers() {
    Fixture f;
    f.notification(1, {}, {});
    f.freeze();
    const auto before = f.scheduler.diagnostics();
    const auto attempts = f.backend.statistics().allocationAttempts;
    CHECK(f.scheduler.publish<TrackedPayload>(1, f.lifetime, 9) == Admission::NoSubscribers);
    const auto after = f.scheduler.diagnostics();
    CHECK(f.lifetime.constructed == 0 && f.backend.statistics().allocationAttempts == attempts);
    CHECK(after.payload.inlineStorage.allocations == before.payload.inlineStorage.allocations);
    CHECK(after.payload.backendStorage.allocations == before.payload.backendStorage.allocations);
    f.checkRecovered();
}

void notificationDelivery() {
    Fixture f;
    const auto first = f.addConsumer(0, 0);
    const auto shared = f.addConsumer(1, 0);
    const auto remote = f.addConsumer(2, 1);
    f.notification(1, {}, {first});
    f.notification(2, {}, {first, shared, remote});
    f.freeze();
    std::vector<unsigned> deliveries;
    for (unsigned i = 0; i < 3; ++i) {
        f.listeners[i].notification = [&, i](const NotificationContext& context) {
            CHECK(xTaskGetCurrentTaskHandle() == &f.tasks[i == 2 ? 1 : 0]);
            const auto* value = context.get<TrackedPayload>();
            CHECK(value && !context.get<TestPayload>());
            CHECK(value->value == (context.topic() == 1 ? 10u : 20u));
            CHECK(f.lifetime.destroyed == (context.topic() == 1 ? 0u : 1u));
            deliveries.push_back(i * 10 + context.topic());
        };
    }
    CHECK(f.scheduler.publish<TrackedPayload>(1, f.lifetime, 10) == Admission::Accepted);
    CHECK(f.dispatch(3, first) == 0 && f.dispatch(0, 255) == 0);
    CHECK(f.dispatch(0, shared) == 1 && f.lifetime.destroyed == 1);
    CHECK(f.scheduler.publish<TrackedPayload>(2, f.lifetime, 20) == Admission::Accepted);
    CHECK(f.dispatch(0, first) == 2 && f.lifetime.destroyed == 1);
    CHECK(f.scheduler.diagnostics().payload.inUse == 1);
    CHECK(f.dispatch(1, remote) == 1 && f.lifetime.destroyed == 2);
    CHECK((deliveries == std::vector<unsigned>{1, 2, 12, 22}));
    f.checkRecovered();
}

template<class F>
std::vector<EventScheduler::ExecutionIntentToken> fillIntents(F& f, Consumer consumer, size_t count,
                                                               QueuePriority priority = QueuePriority::Low);

template<class F>
void cancelIntents(F& f, const std::vector<EventScheduler::ExecutionIntentToken>& intents);

void notificationReplacement() {
    Fixture f;
    const auto first = f.addConsumer(0, 0);
    const auto remote = f.addConsumer(1, 1);
    f.notification(1, {QueuePriority::Normal, true}, {first, remote});
    f.notification(2, {}, {first});
    f.notification(3, {QueuePriority::High, false}, {first});
    f.freeze();
    std::vector<uint32_t> seen;
    f.listeners[0].notification = [&](const NotificationContext& context) {
        const auto* value = context.get<TrackedPayload>();
        CHECK(value);
        seen.push_back(value->value);
    };
    f.listeners[1].notification = f.listeners[0].notification;
    CHECK(f.scheduler.publish<TrackedPayload>(1, f.lifetime, 10) == Admission::Accepted);
    CHECK(f.scheduler.publish<TrackedPayload>(2, f.lifetime, 20) == Admission::Accepted);
    CHECK(f.scheduler.publish<TrackedPayload>(1, f.lifetime, 11) == Admission::Accepted);
    CHECK(f.lifetime.destroyed == 1 && f.scheduler.diagnostics().queue.replacements == 1);
    CHECK(f.dispatch(0, first) == 1);
    CHECK((seen == std::vector<uint32_t>{11}));
    const auto intents = fillIntents(f, first, 61);
    CHECK(f.scheduler.publish<TrackedPayload>(3, f.lifetime, 30) == Admission::QueueFull);
    CHECK(f.scheduler.diagnostics().queue.evictions == 0 && f.lifetime.destroyed == 1);
    cancelIntents(f, intents);
    CHECK(f.scheduler.publish<TrackedPayload>(1, f.lifetime, 12) == Admission::Accepted);
    CHECK(f.scheduler.diagnostics().queue.replacements == 1 && f.scheduler.diagnostics().queue.occupancy == 3);
    CHECK(f.dispatch(1, remote) == 1);
    CHECK(f.dispatch(0, first) == 2 && f.dispatch(1, remote) == 1);
    CHECK((seen == std::vector<uint32_t>{11, 11, 20, 12, 12}));
    CHECK(f.lifetime.destroyed == 4);
    f.checkRecovered();
}

template<class F>
std::vector<EventScheduler::ExecutionIntentToken> fillIntents(F& f, Consumer consumer, size_t count,
                                                               QueuePriority priority) {
    std::vector<EventScheduler::ExecutionIntentToken> intents;
    for (size_t i = 0; i < count; ++i) {
        const auto result = f.requestExecution(0, consumer, 1, priority);
        CHECK(result.admission == Admission::Accepted && result.token);
        intents.push_back(result.token);
    }
    return intents;
}

template<class F>
void cancelIntents(F& f, const std::vector<EventScheduler::ExecutionIntentToken>& intents) {
    TaskScope task(f.tasks[0]);
    for (const auto token : intents) {
        CHECK(f.scheduler.cancelExecution(token));
    }
}

void notificationEviction() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 0);
    f.notification(1, {QueuePriority::Low, true}, {handler});
    f.notification(2, {QueuePriority::High, false}, {handler});
    f.request(3, requestPolicy(4, QueuePriority::Low), handler);
    f.freeze();
    f.listeners[1].notification = [](const NotificationContext& context) { CHECK(context.topic() == 2); };
    f.listeners[1].request = [](RequestContext& context) { CHECK(context.complete(Completion::Success)); };
    unsigned responses = 0;
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.topic() == 4 && context.status() == Completion::Success);
        ++responses;
    };
    CHECK(f.scheduler.publish<TrackedPayload>(1, f.lifetime, 1) == Admission::Accepted);
    CHECK((f.scheduler.request<TestPayload, TestPayload>(requester, 3, TestPayload{2}).admission == Admission::Accepted));
    const auto intents = fillIntents(f, requester, 61);
    CHECK(f.scheduler.diagnostics().queue.occupancy == 63);
    CHECK(f.scheduler.publish<TestPayload>(2, TestPayload{3}) == Admission::Accepted);
    CHECK(f.lifetime.destroyed == 1 && f.scheduler.diagnostics().queue.evictions == 1);
    CHECK(f.scheduler.publish<TestPayload>(2, TestPayload{4}) == Admission::QueueFull);
    CHECK(f.scheduler.diagnostics().queue.evictions == 1);
    cancelIntents(f, intents);
    CHECK(f.dispatch(0, requester) == 3 && responses == 1);
    f.checkRecovered();
}

void starvationProtectedEviction() {
    Fixture f;
    const auto low = f.addConsumer(0, 0);
    const auto high = f.addConsumer(1, 1);
    f.notification(1, {QueuePriority::Low, true}, {low});
    f.notification(2, {QueuePriority::High, false}, {high});
    f.freeze();
    CHECK(f.scheduler.publish<TestPayload>(1, TestPayload{1}) == Admission::Accepted);
    for (unsigned i = 0; i < 3; ++i) {
        CHECK(f.scheduler.publish<TestPayload>(2, TestPayload{i}) == Admission::Accepted);
        CHECK(f.dispatch(1, high) == 1);
    }
    const auto intents = fillIntents(f, low, 62);
    CHECK(f.scheduler.publish<TestPayload>(2, TestPayload{4}) == Admission::QueueFull);
    CHECK(f.scheduler.diagnostics().queue.evictions == 0);
    cancelIntents(f, intents);
    CHECK(f.scheduler.publish<TestPayload>(2, TestPayload{5}) == Admission::Accepted);
    CHECK(f.dispatch(1, high) == 0 && f.dispatch(0, low) == 1 && f.dispatch(1, high) == 1);
    f.checkRecovered();
}

void requestResponseDelivery() {
    Fixture f;
    const auto first = f.addConsumer(0, 0);
    const auto second = f.addConsumer(1, 1);
    const auto handler = f.addConsumer(2, 2);
    f.request(1, requestPolicy(2), handler);
    f.freeze();
    std::vector<EventScheduler::CorrelationId> requested, delivered;
    f.listeners[2].request = [&](RequestContext& context) {
        const auto* payload = context.get<TestPayload>();
        CHECK(context.topic() == 1 && payload && xTaskGetCurrentTaskHandle() == &f.tasks[2]);
        requested.push_back(context.correlationId());
        if (payload->value == 41) {
            CHECK(context.complete<TestPayload>(Completion::Success, TestPayload{42}));
        } else {
            CHECK(payload->value == 43 && context.complete(Completion::Failed));
        }
    };
    f.listeners[0].response = [&](ResponseContext& context) {
        const auto* payload = context.get<TestPayload>();
        CHECK(context.topic() == 2 && context.status() == Completion::Success && payload && payload->value == 42);
        CHECK(xTaskGetCurrentTaskHandle() == &f.tasks[0]);
        delivered.push_back(context.correlationId());
    };
    f.listeners[1].response = [&](ResponseContext& context) {
        CHECK(context.topic() == 2 && context.status() == Completion::Failed && !context.get<TestPayload>());
        CHECK(xTaskGetCurrentTaskHandle() == &f.tasks[1]);
        delivered.push_back(context.correlationId());
    };
    const auto a = f.scheduler.request<TestPayload, TestPayload>(first, 1, TestPayload{41});
    const auto b = f.scheduler.request<TestPayload, TestPayload>(second, 1, TestPayload{43});
    CHECK(a.admission == Admission::Accepted && a.correlationId != InvalidCorrelation);
    CHECK(b.admission == Admission::Accepted && b.correlationId > a.correlationId);
    CHECK(f.dispatch(2, handler) == 2 && f.dispatch(1, second) == 0);
    CHECK(f.dispatch(0, first) == 1 && f.dispatch(1, second) == 1 && f.dispatch(0, first) == 0);
    CHECK((requested == std::vector<EventScheduler::CorrelationId>{a.correlationId, b.correlationId}));
    CHECK(delivered == requested);
    f.checkRecovered();
}

void queueAdmissionFailure() {
    Fixture f;
    const auto consumer = f.addConsumer(0, 0);
    f.notification(1, {}, {consumer});
    f.request(2, requestPolicy(3), consumer);
    f.freeze();
    const auto intents = fillIntents(f, consumer, 63);
    const auto before = f.scheduler.diagnostics();
    const auto rejected = f.scheduler.request<TestPayload, TestPayload>(consumer, 2, TestPayload{1});
    CHECK(rejected.admission == Admission::QueueFull && rejected.correlationId == InvalidCorrelation);
    CHECK(f.scheduler.publish<TestPayload>(1, TestPayload{1}) == Admission::QueueFull);
    const auto after = f.scheduler.diagnostics();
    CHECK(after.queue.occupancy == 63 && !after.queue.ordinaryReservations && after.freeResponses == 8);
    CHECK(after.payload.inlineStorage.allocations == before.payload.inlineStorage.allocations &&
          after.payload.backendStorage.allocations == before.payload.backendStorage.allocations);
    cancelIntents(f, intents);
    f.listeners[0].request = [](RequestContext& context) { CHECK(context.complete(Completion::Success)); };
    CHECK((f.scheduler.request<TestPayload, TestPayload>(consumer, 2, TestPayload{2}).admission == Admission::Accepted));
    CHECK(f.dispatch(0, consumer) == 2);
    f.checkRecovered();
}

void payloadAdmissionFailure() {
    struct alignas(8) BackendPayload { unsigned char bytes[96]; };
    struct LargePayload { unsigned char bytes[3712]; };
    struct MediumPayload { unsigned char bytes[384]; };
    struct TooLarge { unsigned char bytes[4000]; };
    struct FailedConstruction {
        FailedConstruction() { throw std::runtime_error("request construction"); }
    };
    Fixture f;
    const auto consumer = f.addConsumer(0, 0);
    f.request(1, requestPolicy(2), consumer);
    f.freeze();
    std::array<PayloadManager::Handle, 5> holdings{};
    constexpr PayloadManager::Owner owner = 10;
    CHECK(f.payloads.reserve<LargePayload>(owner, PayloadCapacity::Ordinary, false, holdings[0]) == PayloadManager::Result::Ok);
    CHECK(f.payloads.reserve<MediumPayload>(owner, PayloadCapacity::Ordinary, false, holdings[1]) == PayloadManager::Result::Ok);
    for (size_t i = 2; i < holdings.size(); ++i) {
        CHECK(f.payloads.reserve<BackendPayload>(owner, PayloadCapacity::Ordinary, false, holdings[i]) ==
              PayloadManager::Result::Ok);
    }
    const auto full = f.backend.statistics();
    const auto exhausted = f.scheduler.request<BackendPayload, TestPayload>(consumer, 1);
    CHECK(exhausted.admission == Admission::PayloadCapacityExhausted && exhausted.correlationId == InvalidCorrelation);
    CHECK(f.backend.statistics().allocatedBytes == full.allocatedBytes);
    CHECK(f.scheduler.diagnostics().freeResponses == 8 && !f.scheduler.diagnostics().queue.occupancy);
    for (auto handle : holdings) {
        CHECK(f.payloads.rollback(handle, owner) == PayloadManager::Result::Ok);
    }
    f.checkRecovered();
    const auto noResponse = f.scheduler.request<TestPayload, TooLarge>(consumer, 1, TestPayload{2});
    CHECK(noResponse.admission == Admission::PayloadCapacityExhausted && noResponse.correlationId == InvalidCorrelation);
    f.checkRecovered();
    const auto failed = f.scheduler.request<FailedConstruction, TestPayload>(consumer, 1);
    CHECK(failed.admission == Admission::PayloadConstructionFailed && failed.correlationId == InvalidCorrelation);
    f.checkRecovered();
    f.listeners[0].request = [](RequestContext& context) { CHECK(context.complete(Completion::Success)); };
    CHECK((f.scheduler.request<TestPayload, TestPayload>(consumer, 1, TestPayload{3}).admission == Admission::Accepted));
    CHECK(f.dispatch(0, consumer) == 2);
    f.checkRecovered();
}

void terminalCompletion() {
    struct ThrowingResponse {
        ThrowingResponse() { throw std::runtime_error("response construction"); }
    };
    Fixture f;
    const auto consumer = f.addConsumer(0, 0);
    f.request(1, requestPolicy(2, QueuePriority::Normal, 9), consumer);
    f.freeze();
    unsigned scenario = 0;
    f.listeners[0].request = [&](RequestContext& context) {
        const auto* payload = context.get<TrackedPayload>();
        CHECK(payload && payload->value == scenario);
        CHECK(f.scheduler.diagnostics().execution.activeOperation == 9);
        switch (scenario) {
            case 0:
                CHECK(context.complete<TestPayload>(Completion::Success, TestPayload{88}));
                CHECK(!context.complete(Completion::Failed));
                break;
            case 1:
                CHECK(context.complete(Completion::Failed));
                CHECK(!context.complete<TestPayload>(Completion::Success, TestPayload{0}));
                break;
            case 2: break;
            case 3:
                CHECK(!context.complete<uint64_t>(Completion::Success, uint64_t{77}));
                CHECK(context.complete(Completion::Success));
                break;
            case 4:
                CHECK(!context.complete<ThrowingResponse>(Completion::Success));
                break;
            case 5:
                CHECK(context.complete<TrackedPayload>(Completion::Success, f.lifetime, 99));
                throw std::runtime_error("request callback");
        }
    };
    unsigned replies = 0;
    EventScheduler::CorrelationId correlation = InvalidCorrelation;
    f.listeners[0].response = [&](ResponseContext& context) {
        ++replies;
        CHECK(context.topic() == 2 && context.correlationId() == correlation);
        CHECK(f.scheduler.diagnostics().execution.activeOperation == EventSchedulerTypes::NoExecutionOperation);
        CHECK(f.lifetime.destroyed == scenario + 1 + (scenario == 5 ? 1 : 0));
        const auto expected = scenario == 0 ? Completion::Success :
                              (scenario == 1 ? Completion::Failed : Completion::InternalError);
        CHECK(context.status() == expected);
        const auto* payload = context.get<TestPayload>();
        CHECK(scenario == 0 ? payload && payload->value == 88 : !payload && !context.get<TrackedPayload>());
    };
    for (; scenario < 6; ++scenario) {
        EventScheduler::RequestResult accepted;
        if (scenario == 4) {
            accepted = f.scheduler.request<TrackedPayload, ThrowingResponse>(consumer, 1, f.lifetime, scenario);
        } else if (scenario == 5) {
            accepted = f.scheduler.request<TrackedPayload, TrackedPayload>(consumer, 1, f.lifetime, scenario);
        } else {
            accepted = f.scheduler.request<TrackedPayload, TestPayload>(consumer, 1, f.lifetime, scenario);
        }
        CHECK(accepted.admission == Admission::Accepted && accepted.correlationId > correlation);
        correlation = accepted.correlationId;
        CHECK(f.dispatch(0, consumer) == 2 && replies == scenario + 1);
        CHECK(f.dispatch(0, consumer) == 0);
        f.checkRecovered();
    }
}

void responseAdmissionFailure() {
    CapacityFixture f;
    const auto consumer = f.addConsumer(0, 0);
    f.request(1, requestPolicy(2), consumer);
    f.freeze();
    for (unsigned i = 0; i < 7; ++i) {
        CHECK((f.scheduler.request<TestPayload, TestPayload>(consumer, 1, TestPayload{i}).admission ==
               Admission::Accepted));
    }
    const auto before = f.scheduler.diagnostics();
    const auto attempts = f.backend.statistics().allocationAttempts;
    CHECK(before.reservedResponses == 7 && before.freeResponses == 1 && before.queue.occupancy == 7);
    const auto rejected = f.scheduler.request<TestPayload, TestPayload>(consumer, 1, TestPayload{99});
    CHECK(rejected.admission == Admission::ResponseCapacityExhausted && rejected.correlationId == InvalidCorrelation);
    const auto after = f.scheduler.diagnostics();
    CHECK(after.reservedResponses == 7 && after.queue.occupancy == 7 && !after.queue.ordinaryReservations);
    CHECK(f.backend.statistics().allocationAttempts == attempts);
    CHECK(after.payload.inlineStorage.allocations == before.payload.inlineStorage.allocations);
    CHECK(after.payload.backendStorage.allocations == before.payload.backendStorage.allocations);
    f.listeners[0].request = [](RequestContext& context) { CHECK(context.complete(Completion::Success)); };
    CHECK(f.dispatch(0, consumer) == 14);
    f.checkRecovered();
    CHECK((f.scheduler.request<TestPayload, TestPayload>(consumer, 1, TestPayload{8}).admission ==
           Admission::Accepted));
    CHECK(f.dispatch(0, consumer) == 2);
    f.checkRecovered();
}

void unifiedArbitration() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    const auto subscriber = f.addConsumer(2, 2);
    f.request(1, requestPolicy(2), handler);
    f.notification(3, {}, {subscriber});
    f.notification(4, {QueuePriority::High, false}, {subscriber});
    f.freeze();
    std::vector<unsigned> order;
    f.listeners[1].request = [&](RequestContext& context) {
        order.push_back(context.topic());
        CHECK(context.complete(Completion::Success));
    };
    f.listeners[2].notification = [&](const NotificationContext& context) { order.push_back(context.topic()); };
    f.listeners[0].response = [&](ResponseContext& context) {
        order.push_back(context.topic());
        CHECK(f.scheduler.diagnostics().execution.activeOperation == 7);
    };
    CHECK((f.scheduler.request<TestPayload, TestPayload>(requester, 1, TestPayload{1}).admission ==
           Admission::Accepted));
    CHECK(f.scheduler.publish<TestPayload>(3, TestPayload{3}) == Admission::Accepted);
    const auto intent = f.requestExecution(0, requester, 7);
    CHECK(intent.admission == Admission::Accepted);
    CHECK(f.scheduler.publish<TestPayload>(4, TestPayload{4}) == Admission::Accepted);
    CHECK(!f.acquire(0, intent.token) && f.dispatch(1, handler) == 0);
    CHECK(f.dispatch(2, subscriber) == 1 && f.dispatch(1, handler) == 1);
    CHECK(!f.acquire(0, intent.token) && f.dispatch(2, subscriber) == 1);
    CHECK(f.dispatch(0, requester) == 0);
    auto permit = f.acquire(0, intent.token);
    CHECK(permit);
    order.push_back(7);
    CHECK(f.dispatch(0, requester) == 1);
    CHECK((order == std::vector<unsigned>{4, 1, 3, 7, 2}));
    permit.reset();
    f.checkRecovered();
}

void blockedBypasses() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    const auto subscriber = f.addConsumer(2, 2);
    f.request(1, requestPolicy(2, QueuePriority::Low, 5), handler);
    f.notification(3, {QueuePriority::High, false}, {subscriber});
    f.freeze();
    const auto intent = f.requestExecution(0, requester, 6);
    auto permit = f.acquire(0, intent.token);
    CHECK(permit);
    CHECK((f.scheduler.request<TestPayload, TestPayload>(requester, 1, TestPayload{1}).admission ==
           Admission::Accepted));
    f.listeners[1].request = [](RequestContext& context) { CHECK(context.complete(Completion::Success)); };
    for (unsigned i = 0; i < 4; ++i) {
        CHECK(f.scheduler.publish<TestPayload>(3, TestPayload{i}) == Admission::Accepted);
        CHECK(f.dispatch(2, subscriber) == 1 && f.dispatch(1, handler) == 0);
    }
    permit.reset();
    CHECK(f.scheduler.publish<TestPayload>(3, TestPayload{5}) == Admission::Accepted);
    CHECK(f.dispatch(1, handler) == 0 && f.dispatch(2, subscriber) == 1);
    CHECK(f.dispatch(1, handler) == 1 && f.dispatch(0, requester) == 1);
    f.checkRecovered();
}

void executionIntents() {
    static_assert(!std::is_copy_constructible<EventScheduler::ExecutionLease>::value &&
                  !std::is_copy_assignable<EventScheduler::ExecutionLease>::value, "execution leases are move-only");
    Fixture f, other;
    const auto consumer = f.addConsumer(0, 0);
    const auto foreignConsumer = other.addConsumer(0, 0);
    f.freeze();
    other.freeze();
    const auto invalid = f.requestExecution(1, consumer, 1);
    CHECK(invalid.admission == Admission::InvalidConsumer && !invalid.token);
    CHECK(f.requestExecution(0, consumer, 0).admission == Admission::InvalidPolicy);
    const auto first = f.requestExecution(0, consumer, 3);
    CHECK(first.admission == Admission::Accepted && first.token);
    CHECK(!f.acquire(1, first.token) && !other.acquire(0, first.token));
    {
        TaskScope task(f.tasks[1]);
        CHECK(!f.scheduler.cancelExecution(first.token));
    }
    {
        TaskScope task(other.tasks[0]);
        CHECK(!other.scheduler.cancelExecution(first.token));
    }
    auto lease = f.acquire(0, first.token);
    CHECK(lease && !f.acquire(0, first.token));
    {
        TaskScope task(f.tasks[0]);
        CHECK(!f.scheduler.cancelExecution(first.token));
    }
    const auto pending = f.requestExecution(0, consumer, 4);
    CHECK(pending.admission == Admission::Accepted && !f.acquire(0, pending.token));
    CHECK(f.scheduler.diagnostics().deferredExecutions == 1);
    auto moved = std::move(lease);
    CHECK(!lease && moved);
    const auto foreign = other.requestExecution(0, foreignConsumer, 5);
    auto otherLease = other.acquire(0, foreign.token);
    CHECK(otherLease);
    moved = std::move(otherLease);
    CHECK(moved && !otherLease && f.scheduler.diagnostics().execution.completedOperations == 1);
    CHECK(other.scheduler.diagnostics().execution.activeOperation == 5);
    {
        auto automatic = f.acquire(0, pending.token);
        CHECK(automatic && f.scheduler.diagnostics().execution.activeOperation == 4);
    }
    CHECK(f.scheduler.diagnostics().execution.completedOperations == 2);
    moved.reset();
    moved.reset();
    CHECK(other.scheduler.diagnostics().execution.completedOperations == 1);
    const auto cancel = f.requestExecution(0, consumer, 6);
    CHECK(cancel.admission == Admission::Accepted);
    {
        TaskScope task(f.tasks[0]);
        CHECK(f.scheduler.cancelExecution(cancel.token) && !f.scheduler.cancelExecution(cancel.token));
    }
    CHECK(!f.acquire(0, cancel.token) && f.scheduler.diagnostics().cancelledExecutions == 1);
    f.checkRecovered();
    other.checkRecovered();
}

void executionSerialization() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    f.notification(3, {QueuePriority::Low, false}, {handler});
    f.request(1, requestPolicy(2, QueuePriority::High, 7), handler);
    f.freeze();
    const auto blocker = f.requestExecution(0, requester, 8);
    auto lease = f.acquire(0, blocker.token);
    CHECK(lease);
    const auto pending = f.requestExecution(0, requester, 9, QueuePriority::Low);
    CHECK(pending.admission == Admission::Accepted && !f.acquire(0, pending.token));
    bool called = false;
    bool replied = false;
    f.listeners[1].notification = [&](const NotificationContext& context) {
        CHECK(context.topic() == 3 && !called && f.scheduler.diagnostics().execution.activeOperation == 8);
    };
    f.listeners[1].request = [&](RequestContext& context) {
        const auto state = f.scheduler.diagnostics();
        CHECK(state.execution.activeOperation == 7 && state.execution.activeConsumer == handler);
        CHECK(!state.readyResponses && f.lifetime.destroyed == 0);
        CHECK(context.get<TrackedPayload>() && context.complete(Completion::Success));
        called = true;
    };
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(called && context.status() == Completion::Success && f.lifetime.destroyed == 1);
        CHECK(f.scheduler.diagnostics().execution.activeOperation == EventSchedulerTypes::NoExecutionOperation);
        CHECK(f.scheduler.diagnostics().payload.inUse == 0);
        replied = true;
    };
    CHECK((f.scheduler.request<TrackedPayload, TestPayload>(requester, 1, f.lifetime, 1).admission ==
           Admission::Accepted));
    CHECK(f.scheduler.publish<TestPayload>(3, TestPayload{3}) == Admission::Accepted);
    CHECK(f.dispatch(1, handler) == 1 && !called && !replied);
    lease.reset();
    CHECK(!f.acquire(0, pending.token));
    CHECK(f.dispatch(1, handler) == 1 && called && !replied);
    CHECK(!f.acquire(0, pending.token));
    CHECK(f.dispatch(0, requester) == 1 && replied);
    auto resumed = f.acquire(0, pending.token);
    CHECK(resumed && f.scheduler.diagnostics().execution.activeOperation == 9);
    resumed.reset();
    CHECK(f.scheduler.diagnostics().execution.completedOperations == 3);
    f.checkRecovered();
}

template<class F>
void protectedCapacity(F& f, unsigned ordinaryRequests) {
    const auto consumer = f.addConsumer(0, 0);
    f.request(1, requestPolicy(2), consumer);
    f.request(3, requestPolicy(4, QueuePriority::High, 0, EventScheduler::LifecycleMode::Restart), consumer);
    f.freeze();
    unsigned lifecycleReplies = 0;
    f.listeners[0].request = [&](RequestContext& context) {
        CHECK(context.topic() == 1 || (context.topic() == 3 &&
              f.scheduler.lifecycleState() == EventScheduler::LifecycleState::Quiescent));
        CHECK(context.complete(Completion::Success));
    };
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.status() == Completion::Success && !context.get<TestPayload>());
        lifecycleReplies += context.topic() == 4;
    };
    for (unsigned i = 0; i < ordinaryRequests; ++i) {
        CHECK((f.scheduler.template request<TestPayload, TestPayload>(consumer, 1, TestPayload{i}).admission ==
               Admission::Accepted));
    }
    const auto intents = fillIntents(f, consumer, 63 - ordinaryRequests);
    const auto before = f.scheduler.diagnostics();
    CHECK(before.queue.occupancy == 63 && before.reservedResponses == ordinaryRequests);
    const auto lifecycle = f.scheduler.template request<TestPayload, TestPayload>(consumer, 3, TestPayload{13});
    CHECK(lifecycle.admission == Admission::Accepted && lifecycle.correlationId != InvalidCorrelation);
    const auto saturated = f.scheduler.diagnostics();
    CHECK(saturated.queue.occupancy == 64 && saturated.reservedResponses == ordinaryRequests + 1);
    CHECK(saturated.lifecycleState == EventScheduler::LifecycleState::Draining);
    const auto rejected = f.scheduler.template request<TestPayload, TestPayload>(consumer, 3, TestPayload{14});
    CHECK(rejected.admission == Admission::LifecycleBlocked && rejected.correlationId == InvalidCorrelation);
    cancelIntents(f, intents);
    CHECK(f.dispatch(0, consumer) == 2 * ordinaryRequests + 2);
    CHECK(lifecycleReplies == 1 && f.scheduler.lifecycleState() == EventScheduler::LifecycleState::Quiescent);
    CHECK(f.scheduler.abortLifecycle(lifecycle.correlationId));
    CHECK(f.scheduler.lifecycleState() == EventScheduler::LifecycleState::Running);
    f.checkRecovered();
}

void protectedQueueCapacity() {
    Fixture f;
    protectedCapacity(f, 0);
}

void protectedResponseCapacity() {
    CapacityFixture f;
    protectedCapacity(f, 7);
}

uint32_t takeHints(Task& task, TickType_t timeout = 0) {
    TaskScope scope(task);
    return ulTaskNotifyTake(pdTRUE, timeout);
}

void wakeAdmissionAndDeduplication() {
    Fixture f;
    const auto first = f.addConsumer(0, 0);
    const auto shared = f.addConsumer(1, 0);
    f.notification(1, {}, {first, shared});
    f.freeze();
    unsigned callbacks = 0;
    for (unsigned i = 0; i < 2; ++i) {
        f.listeners[i].notification = [&](const NotificationContext& context) {
            CHECK(xTaskGetCurrentTaskHandle() == &f.tasks[0]);
            CHECK(context.topic() == 1 && context.get<TestPayload>() && context.get<TestPayload>()->value == 12);
            ++callbacks;
        };
    }
    CHECK(f.scheduler.publish<TestPayload>(1, TestPayload{12}) == Admission::Accepted);
    CHECK(takeHints(f.tasks[1]) == 0);
    CHECK(takeHints(f.tasks[0], portMAX_DELAY) == 1);
    CHECK(f.dispatch(0, shared) == 2 && callbacks == 2);
    CHECK(takeHints(f.tasks[0]) == 0);
    f.checkRecovered();
}

void wakeWinnerAndResponse() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto responder = f.addConsumer(1, 1);
    const auto high = f.addConsumer(2, 2);
    f.notification(1, {QueuePriority::High, false}, {high});
    f.request(2, requestPolicy(3), responder);
    f.freeze();
    Gate highInCallback, finishHigh;
    f.listeners[2].notification = [&](const NotificationContext& context) {
        CHECK(context.topic() == 1);
        highInCallback.open();
        finishHigh.wait();
    };
    CHECK(f.scheduler.publish<TestPayload>(1, TestPayload{1}) == Admission::Accepted);
    const auto accepted = f.scheduler.request<TestPayload, TestPayload>(requester, 2, TestPayload{42});
    CHECK(accepted.admission == Admission::Accepted && accepted.correlationId != InvalidCorrelation);
    f.listeners[1].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == accepted.correlationId);
        CHECK(context.get<TestPayload>() && context.get<TestPayload>()->value == 42);
        CHECK(context.complete(Completion::Success));
    };
    unsigned responses = 0;
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.correlationId() == accepted.correlationId && context.topic() == 3);
        CHECK(context.status() == Completion::Success && !context.get<TestPayload>());
        ++responses;
    };
    CHECK(takeHints(f.tasks[0]) == 0 && takeHints(f.tasks[1]) == 0);
    auto requestWorker = runTask(f.tasks[1], [&] {
        CHECK(ulTaskNotifyTake(pdTRUE, portMAX_DELAY) > 0);
        return f.dispatch(1, responder);
    });
    auto highWorker = runTask(f.tasks[2], [&] {
        CHECK(ulTaskNotifyTake(pdTRUE, portMAX_DELAY) > 0);
        return f.dispatch(2, high);
    });
    highInCallback.wait();
    CHECK(await(requestWorker) == 1);
    CHECK(takeHints(f.tasks[0], portMAX_DELAY) > 0);
    CHECK(f.dispatch(0, requester) == 1 && responses == 1);
    finishHigh.open();
    CHECK(await(highWorker) == 1);
    f.checkRecovered();
}

void wakePermitReleaseAndCancellation() {
    Fixture f;
    const auto owner = f.addConsumer(0, 0);
    const auto worker = f.addConsumer(1, 1);
    f.request(1, requestPolicy(2, QueuePriority::Normal, 3), worker);
    f.notification(3, {QueuePriority::Low, false}, {worker});
    f.freeze();
    unsigned requests = 0, responses = 0, notifications = 0;
    f.listeners[1].request = [&](RequestContext& context) {
        CHECK(f.scheduler.diagnostics().execution.activeOperation == 3);
        ++requests;
        CHECK(context.complete(Completion::Success));
    };
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.topic() == 2 && context.status() == Completion::Success);
        ++responses;
    };
    f.listeners[1].notification = [&](const NotificationContext& context) {
        CHECK(context.topic() == 3);
        ++notifications;
    };
    const auto blocker = f.requestExecution(0, owner, 9);
    auto lease = f.acquire(0, blocker.token);
    CHECK(lease && takeHints(f.tasks[0]) > 0);
    CHECK((f.scheduler.request<TestPayload, TestPayload>(owner, 1, TestPayload{1}).admission == Admission::Accepted));
    CHECK(takeHints(f.tasks[1]) == 0);
    lease.reset();
    CHECK(takeHints(f.tasks[1], portMAX_DELAY) > 0 && f.dispatch(1, worker) == 1);
    CHECK(takeHints(f.tasks[0], portMAX_DELAY) > 0 && f.dispatch(0, owner) == 1);
    const auto intent = f.requestExecution(0, owner, 10, QueuePriority::High);
    CHECK(intent.admission == Admission::Accepted);
    CHECK(f.scheduler.publish<TestPayload>(3, TestPayload{3}) == Admission::Accepted);
    CHECK(takeHints(f.tasks[1]) == 0);
    {
        TaskScope task(f.tasks[0]);
        CHECK(f.scheduler.cancelExecution(intent.token));
    }
    CHECK(takeHints(f.tasks[1], portMAX_DELAY) > 0 && f.dispatch(1, worker) == 1);
    CHECK(requests == 1 && responses == 1 && notifications == 1);
    f.checkRecovered();
}

void wakeDuringDrainAndBeforeWait() {
    Fixture f;
    const auto first = f.addConsumer(0, 0);
    const auto shared = f.addConsumer(1, 0);
    f.notification(1, {}, {first});
    f.notification(2, {}, {shared});
    f.freeze();
    Gate intentPosted, firstPosted, firstCallback, secondPosted, aboutToWait, thirdPosted;
    std::vector<uint32_t> receipts; // Accessed only by the worker until it joins.
    f.listeners[0].notification = [&](const NotificationContext& context) {
        const auto* payload = context.get<TestPayload>();
        CHECK(context.topic() == 1 && payload && payload->value == 1);
        receipts.push_back(payload->value);
        firstCallback.open();
        secondPosted.wait();
    };
    f.listeners[1].notification = [&](const NotificationContext& context) {
        const auto* payload = context.get<TestPayload>();
        CHECK(context.topic() == 2 && payload);
        receipts.push_back(payload->value);
    };
    auto consumer = runTask(f.tasks[0], [&] {
        auto pending = f.scheduler.requestExecution(first, 27, QueuePriority::High);
        CHECK(pending.admission == Admission::Accepted);
        intentPosted.open();
        firstPosted.wait();
        size_t callbacks = 0, permits = 0;
        const auto drain = [&] {
            for (unsigned pass = 0; pass < 8; ++pass) {
                const auto delivered = f.dispatch(0, first);
                callbacks += delivered;
                auto permit = pending.token ? f.scheduler.tryAcquireExecution(pending.token) :
                                              EventScheduler::ExecutionLease{};
                if (permit) {
                    ++permits;
                    pending.token = {};
                    permit.reset();
                } else if (!delivered) {
                    return;
                }
            }
            CHECK(false);
        };
        CHECK(ulTaskNotifyTake(pdTRUE, portMAX_DELAY) > 0);
        drain();
        CHECK(callbacks == 2 && permits == 1);
        // Any hints posted during the drain receive their own processing pass.
        for (unsigned pass = 0; ulTaskNotifyTake(pdTRUE, 0) != 0; ++pass) {
            CHECK(pass < 8);
            drain();
        }
        aboutToWait.open();
        thirdPosted.wait();
        CHECK(ulTaskNotifyTake(pdTRUE, portMAX_DELAY) > 0);
        drain();
        CHECK(callbacks == 3 && permits == 1);
        return callbacks;
    });
    intentPosted.wait();
    CHECK(f.scheduler.publish<TestPayload>(1, TestPayload{1}) == Admission::Accepted);
    firstPosted.open();
    firstCallback.wait();
    CHECK(f.scheduler.publish<TestPayload>(2, TestPayload{2}) == Admission::Accepted);
    secondPosted.open();
    aboutToWait.wait();
    CHECK(f.scheduler.publish<TestPayload>(2, TestPayload{3}) == Admission::Accepted);
    thirdPosted.open();
    CHECK(await(consumer) == 3);
    CHECK((receipts == std::vector<uint32_t>{1, 2, 3}));
    f.checkRecovered();
}

struct GatedPayload
{
    GatedPayload(PayloadLifetime& lifetime, uint32_t value, Gate* entered = nullptr, Gate* resume = nullptr)
        : lifetime(lifetime), value(value) {
        ++lifetime.constructed;
        if (entered) {
            entered->open();
            resume->wait();
        }
    }
    ~GatedPayload() { ++lifetime.destroyed; }
    GatedPayload(const GatedPayload&) = delete;
    GatedPayload& operator=(const GatedPayload&) = delete;

    PayloadLifetime& lifetime;
    uint32_t value;
};

void concurrentPublishers() {
    Fixture f;
    const auto receiver = f.addConsumer(0, 0);
    f.notification(1, {}, {receiver});
    f.freeze();
    Gate firstConstructing, resumeFirst;
    std::vector<uint32_t> received;
    f.listeners[0].notification = [&](const NotificationContext& context) {
        const auto* payload = context.get<GatedPayload>();
        CHECK(context.topic() == 1 && payload);
        received.push_back(payload->value);
    };
    auto first = runTask(f.tasks[1], [&] {
        return f.scheduler.publish<GatedPayload>(1, f.lifetime, 11, &firstConstructing, &resumeFirst);
    });
    firstConstructing.wait();
    const auto staged = f.scheduler.diagnostics();
    CHECK(staged.stagedOrdinaryAdmissions == 1 && staged.queue.ordinaryReservations == 1);
    auto second = runTask(f.tasks[2], [&] {
        return f.scheduler.publish<GatedPayload>(1, f.lifetime, 22);
    });
    CHECK(await(second) == Admission::Accepted);
    CHECK(takeHints(f.tasks[0], portMAX_DELAY) > 0 && f.dispatch(0, receiver) == 1);
    CHECK((received == std::vector<uint32_t>{22}));
    CHECK(f.scheduler.diagnostics().queue.ordinaryReservations == 1 && f.lifetime.destroyed == 1);
    resumeFirst.open();
    CHECK(await(first) == Admission::Accepted);
    CHECK(takeHints(f.tasks[0], portMAX_DELAY) > 0 && f.dispatch(0, receiver) == 1);
    CHECK((received == std::vector<uint32_t>{22, 11}) && f.lifetime.destroyed == 2);
    f.checkRecovered();
}

void overlappingMulticastCallbacks() {
    Fixture f;
    const auto first = f.addConsumer(0, 0);
    const auto second = f.addConsumer(1, 1);
    f.notification(1, {}, {first, second});
    f.freeze();
    Gate firstEntered, secondEntered, firstDone;
    std::atomic<const TrackedPayload*> firstAddress{nullptr};
    f.listeners[0].notification = [&](const NotificationContext& context) {
        CHECK(xTaskGetCurrentTaskHandle() == &f.tasks[0]);
        const auto* payload = context.get<TrackedPayload>();
        CHECK(payload && payload->value == 45);
        firstAddress.store(payload);
        firstEntered.open();
        secondEntered.wait();
        CHECK(payload->value == 45 && f.lifetime.destroyed == 0);
    };
    f.listeners[1].notification = [&](const NotificationContext& context) {
        CHECK(xTaskGetCurrentTaskHandle() == &f.tasks[1]);
        const auto* payload = context.get<TrackedPayload>();
        CHECK(payload && payload == firstAddress.load() && payload->value == 45);
        CHECK(f.scheduler.diagnostics().queue.occupancy == 0 && f.lifetime.destroyed == 0);
        secondEntered.open();
        firstDone.wait();
        CHECK(payload->value == 45 && f.lifetime.destroyed == 0 && f.scheduler.diagnostics().payload.inUse == 1);
    };
    CHECK(f.scheduler.publish<TrackedPayload>(1, f.lifetime, 45) == Admission::Accepted);
    auto a = runTask(f.tasks[0], [&] {
        CHECK(ulTaskNotifyTake(pdTRUE, portMAX_DELAY) > 0);
        const auto count = f.dispatch(0, first);
        firstDone.open();
        return count;
    });
    firstEntered.wait();
    auto b = runTask(f.tasks[1], [&] {
        CHECK(ulTaskNotifyTake(pdTRUE, portMAX_DELAY) > 0);
        return f.dispatch(1, second);
    });
    CHECK(await(a) == 1 && await(b) == 1);
    CHECK(f.lifetime.constructed == 1 && f.lifetime.destroyed == 1);
    f.checkRecovered();
}

void concurrentAdmissionAndResponse() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    f.request(1, requestPolicy(2), handler);
    f.freeze();
    Gate firstResponseEntered, finishFirstResponse;
    std::vector<EventScheduler::CorrelationId> replies; // Only the requester worker writes.
    f.listeners[1].request = [&](RequestContext& context) {
        const auto* payload = context.get<TestPayload>();
        CHECK(payload && xTaskGetCurrentTaskHandle() == &f.tasks[1]);
        CHECK(context.complete<TrackedPayload>(Completion::Success, f.lifetime, payload->value));
    };
    f.listeners[0].response = [&](ResponseContext& context) {
        const auto* payload = context.get<TrackedPayload>();
        CHECK(context.topic() == 2 && context.status() == Completion::Success && payload);
        replies.push_back(context.correlationId());
        if (payload->value == 1) {
            firstResponseEntered.open();
            finishFirstResponse.wait();
            CHECK(payload->value == 1 && f.lifetime.destroyed == 0);
        } else {
            CHECK(payload->value == 2 && f.lifetime.destroyed == 1);
        }
    };
    const auto first = f.scheduler.request<TestPayload, TrackedPayload>(requester, 1, TestPayload{1});
    CHECK(first.admission == Admission::Accepted && f.dispatch(1, handler) == 1);
    auto delivery = runTask(f.tasks[0], [&] {
        CHECK(ulTaskNotifyTake(pdTRUE, portMAX_DELAY) > 0);
        return f.dispatch(0, requester);
    });
    firstResponseEntered.wait();
    auto admission = runTask(f.tasks[2], [&] {
        return f.scheduler.request<TestPayload, TrackedPayload>(requester, 1, TestPayload{2});
    });
    const auto second = await(admission);
    CHECK(second.admission == Admission::Accepted && second.correlationId > first.correlationId);
    CHECK(takeHints(f.tasks[1], portMAX_DELAY) > 0 && f.dispatch(1, handler) == 1);
    CHECK(f.scheduler.diagnostics().readyResponses == 1 && f.lifetime.destroyed == 0);
    finishFirstResponse.open();
    CHECK(await(delivery) == 2);
    CHECK((replies == std::vector<EventScheduler::CorrelationId>{first.correlationId, second.correlationId}));
    CHECK(f.lifetime.constructed == 2 && f.lifetime.destroyed == 2);
    f.checkRecovered();
}

void executionContention() {
    Fixture f;
    const auto first = f.addConsumer(0, 0);
    const auto second = f.addConsumer(1, 1);
    f.freeze();
    const auto initial = f.requestExecution(0, first, 30);
    auto held = f.acquire(0, initial.token);
    CHECK(held);
    Gate contenderBlocked, contenderAcquired, contenderFinish;
    auto contender = runTask(f.tasks[1], [&] {
        const auto pending = f.scheduler.requestExecution(second, 31, QueuePriority::High);
        CHECK(pending.admission == Admission::Accepted);
        CHECK(!f.scheduler.tryAcquireExecution(pending.token));
        CHECK(f.scheduler.diagnostics().execution.activeConsumer == first);
        contenderBlocked.open();
        CHECK(ulTaskNotifyTake(pdTRUE, portMAX_DELAY) > 0);
        auto granted = f.scheduler.tryAcquireExecution(pending.token);
        CHECK(granted && f.scheduler.diagnostics().execution.activeConsumer == second);
        contenderAcquired.open();
        contenderFinish.wait();
    });
    contenderBlocked.wait();
    const auto waiting = f.scheduler.diagnostics();
    CHECK(waiting.execution.activeOperation == 30 && waiting.pendingExecutionIntents == 1 &&
          waiting.deferredExecutions == 1);
    held.reset();
    contenderAcquired.wait();
    CHECK(f.scheduler.diagnostics().execution.activeOperation == 31);
    CHECK(!f.acquire(0, initial.token));
    contenderFinish.open();
    await(contender);
    CHECK(f.scheduler.diagnostics().execution.completedOperations == 2);
    f.checkRecovered();
}

void reentrantAdmission() {
    Fixture f;
    const auto consumer = f.addConsumer(0, 0);
    f.notification(1, {}, {consumer});
    f.notification(2, {}, {consumer});
    f.request(3, requestPolicy(4), consumer);
    f.freeze();
    std::vector<unsigned> order;
    auto correlation = InvalidCorrelation;
    f.listeners[0].notification = [&](const NotificationContext& context) {
        order.push_back(context.topic());
        if (context.topic() == 1) {
            const auto* held = context.get<TrackedPayload>();
            CHECK(held && held->value == 7);
            CHECK(f.scheduler.publish<TestPayload>(2, TestPayload{8}) == Admission::Accepted);
            const auto result = f.scheduler.request<TestPayload, TestPayload>(consumer, 3, TestPayload{9});
            CHECK(result.admission == Admission::Accepted && result.correlationId != InvalidCorrelation);
            correlation = result.correlationId;
            CHECK(held->value == 7 && f.lifetime.destroyed == 0);
        } else {
            CHECK(context.topic() == 2 && context.get<TestPayload>() && context.get<TestPayload>()->value == 8);
        }
    };
    f.listeners[0].request = [&](RequestContext& context) {
        order.push_back(context.topic());
        CHECK(context.correlationId() == correlation && context.get<TestPayload>() &&
              context.get<TestPayload>()->value == 9 && f.lifetime.destroyed == 1);
        CHECK(context.complete(Completion::Success));
    };
    f.listeners[0].response = [&](ResponseContext& context) {
        order.push_back(context.topic());
        CHECK(context.correlationId() == correlation && context.status() == Completion::Success);
    };
    CHECK(f.scheduler.publish<TrackedPayload>(1, f.lifetime, 7) == Admission::Accepted);
    CHECK(f.dispatch(0, consumer) == 4);
    CHECK((order == std::vector<unsigned>{1, 2, 3, 4}));
    f.checkRecovered();
}

void concurrentAdmissionFailure() {
    struct FailingPayload {
        FailingPayload(Gate& entered, Gate& resume, bool& completedWait) {
            entered.open();
            resume.wait();
            completedWait = true;
            throw std::runtime_error("injected concurrent request construction failure");
        }
    };
    Fixture f;
    const auto consumer = f.addConsumer(0, 0);
    f.request(1, requestPolicy(2), consumer);
    f.freeze();
    Gate failingConstructing, allowFailure;
    bool completedWait = false; // Read only after the worker completes.
    auto failing = runTask(f.tasks[1], [&] {
        return f.scheduler.request<FailingPayload, TestPayload>(consumer, 1, failingConstructing,
                                                               allowFailure, completedWait);
    });
    failingConstructing.wait();
    const auto staged = f.scheduler.diagnostics();
    CHECK(staged.queue.ordinaryReservations == 1 && staged.reservedResponses == 1 && staged.payload.inUse == 2);
    auto accepting = runTask(f.tasks[2], [&] {
        return f.scheduler.request<TrackedPayload, TestPayload>(consumer, 1, f.lifetime, 59);
    });
    const auto accepted = await(accepting);
    CHECK(accepted.admission == Admission::Accepted && accepted.correlationId != InvalidCorrelation);
    CHECK(f.scheduler.diagnostics().reservedResponses == 2);
    allowFailure.open();
    const auto rejected = await(failing);
    CHECK(completedWait && rejected.admission == Admission::PayloadConstructionFailed &&
          rejected.correlationId == InvalidCorrelation);
    const auto state = f.scheduler.diagnostics();
    CHECK(!state.stagedOrdinaryAdmissions && !state.queue.ordinaryReservations && state.queue.occupancy == 1 &&
          state.reservedResponses == 1 && state.payload.inUse == 2);
    unsigned responses = 0;
    f.listeners[0].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == accepted.correlationId && context.get<TrackedPayload>() &&
              context.get<TrackedPayload>()->value == 59);
        CHECK(context.complete(Completion::Success));
    };
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.correlationId() == accepted.correlationId && context.status() == Completion::Success);
        ++responses;
    };
    CHECK(f.dispatch(0, consumer) == 2 && responses == 1 && f.lifetime.destroyed == 1);
    f.checkRecovered();
}

void replacementRevalidation() {
    Fixture f;
    const auto consumer = f.addConsumer(0, 0);
    f.notification(1, {QueuePriority::Normal, true}, {consumer});
    f.notification(2, {}, {consumer});
    f.freeze();
    Gate earlierConstructing, laterConstructing, resumeEarlier, resumeLater;
    CHECK(f.scheduler.publish<GatedPayload>(1, f.lifetime, 1) == Admission::Accepted);
    CHECK(f.scheduler.publish<GatedPayload>(2, f.lifetime, 2) == Admission::Accepted);
    auto earlier = runTask(f.tasks[1], [&] {
        return f.scheduler.publish<GatedPayload>(1, f.lifetime, 3, &earlierConstructing, &resumeEarlier);
    });
    earlierConstructing.wait();
    auto later = runTask(f.tasks[2], [&] {
        return f.scheduler.publish<GatedPayload>(1, f.lifetime, 4, &laterConstructing, &resumeLater);
    });
    laterConstructing.wait();
    const auto staged = f.scheduler.diagnostics();
    CHECK(staged.queue.occupancy == 2 && staged.queue.ordinaryReservations == 0 &&
          staged.stagedOrdinaryAdmissions == 2 && staged.payload.inUse == 4);
    resumeLater.open();
    CHECK(await(later) == Admission::Accepted);
    CHECK(f.scheduler.diagnostics().queue.replacements == 1 && f.lifetime.destroyed == 1);
    resumeEarlier.open();
    CHECK(await(earlier) == Admission::Accepted);
    CHECK(f.scheduler.diagnostics().queue.replacements == 2 && f.scheduler.diagnostics().queue.occupancy == 2);
    CHECK(f.lifetime.destroyed == 2);
    std::vector<uint32_t> delivered;
    f.listeners[0].notification = [&](const NotificationContext& context) {
        const auto* payload = context.get<GatedPayload>();
        CHECK(payload && ((context.topic() == 1 && payload->value == 3) ||
                          (context.topic() == 2 && payload->value == 2)));
        delivered.push_back(payload->value);
    };
    CHECK(f.dispatch(0, consumer) == 2 && (delivered == std::vector<uint32_t>{3, 2}));
    CHECK(f.lifetime.constructed == 4 && f.lifetime.destroyed == 4);
    f.checkRecovered();
}

using LifecycleMode = EventScheduler::LifecycleMode;
using LifecycleState = EventScheduler::LifecycleState;
constexpr Topic LifecycleRequestTopic = 40;
constexpr Topic LifecycleResponseTopic = 41;

void configureLifecycle(Fixture& f, Consumer handler, LifecycleMode mode, uint8_t operation = 0) {
    f.request(LifecycleRequestTopic, requestPolicy(LifecycleResponseTopic, QueuePriority::High, operation, mode),
              handler);
}

void restartDrain() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    const auto subscriber = f.addConsumer(2, 2);
    const auto lifecycle = f.addConsumer(3, 3);
    f.request(1, requestPolicy(2, QueuePriority::High), handler);
    f.notification(3, {}, {subscriber});
    configureLifecycle(f, lifecycle, LifecycleMode::Restart, 7);
    f.freeze();
    const auto ordinary = f.scheduler.request<TrackedPayload, TestPayload>(requester, 1, f.lifetime, 21);
    CHECK(ordinary.admission == Admission::Accepted);
    CHECK(f.scheduler.publish<TrackedPayload>(3, f.lifetime, 22) == Admission::Accepted);
    const auto intent = f.requestExecution(0, requester, 8, QueuePriority::Low);
    CHECK(intent.admission == Admission::Accepted);
    CHECK(f.scheduler.lifecycleState() == LifecycleState::Running);
    const auto restart = f.scheduler.request<TrackedPayload, TrackedPayload>(
        requester, LifecycleRequestTopic, f.lifetime, 23);
    CHECK(restart.admission == Admission::Accepted && restart.correlationId > ordinary.correlationId);
    const auto draining = f.scheduler.diagnostics();
    CHECK(draining.lifecycleState == LifecycleState::Draining && draining.lifecycleMode == LifecycleMode::Restart);
    CHECK(draining.lifecycleCorrelation == restart.correlationId && draining.queue.occupancy == 4);
    CHECK(f.dispatch(3, lifecycle) == 0);
    CHECK(f.scheduler.publish<TestPayload>(3, TestPayload{1}) == Admission::LifecycleBlocked);
    const auto blocked = f.scheduler.request<TestPayload, TestPayload>(requester, 1, TestPayload{1});
    const auto competing = f.scheduler.request<TestPayload, TestPayload>(requester, LifecycleRequestTopic, TestPayload{1});
    CHECK(blocked.admission == Admission::LifecycleBlocked && blocked.correlationId == InvalidCorrelation);
    CHECK(competing.admission == Admission::LifecycleBlocked && competing.correlationId == InvalidCorrelation);
    const auto blockedIntent = f.requestExecution(0, requester, 9);
    CHECK(blockedIntent.admission == Admission::LifecycleBlocked && !blockedIntent.token);

    unsigned ordinaryCallbacks = 0, notifications = 0, lifecycleCallbacks = 0;
    std::vector<EventScheduler::CorrelationId> replies;
    f.listeners[1].request = [&](RequestContext& context) {
        const auto* payload = context.get<TrackedPayload>();
        CHECK(context.correlationId() == ordinary.correlationId && payload && payload->value == 21);
        ++ordinaryCallbacks;
        CHECK(context.complete(Completion::Success));
    };
    f.listeners[2].notification = [&](const NotificationContext& context) {
        CHECK(context.topic() == 3 && context.get<TrackedPayload>() && context.get<TrackedPayload>()->value == 22);
        ++notifications;
    };
    f.listeners[3].request = [&](RequestContext& context) {
        const auto state = f.scheduler.diagnostics();
        CHECK(state.lifecycleState == LifecycleState::Quiescent && state.execution.activeOperation == 7 &&
              state.execution.activeConsumer == lifecycle && state.activeLifecycleDeliveries == 1);
        CHECK(context.correlationId() == restart.correlationId && context.get<TrackedPayload>() &&
              context.get<TrackedPayload>()->value == 23);
        ++lifecycleCallbacks;
        CHECK(context.complete<TrackedPayload>(Completion::Success, f.lifetime, 24));
    };
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.status() == Completion::Success);
        if (context.topic() == 2) {
            CHECK(context.correlationId() == ordinary.correlationId && !context.get<TestPayload>());
        } else {
            CHECK(context.topic() == LifecycleResponseTopic && context.correlationId() == restart.correlationId);
            CHECK(context.get<TrackedPayload>() && context.get<TrackedPayload>()->value == 24);
            CHECK(f.scheduler.diagnostics().execution.activeOperation == 0 && f.lifetime.destroyed == 3);
        }
        replies.push_back(context.correlationId());
    };
    CHECK(f.dispatch(1, handler) == 1 && ordinaryCallbacks == 1);
    CHECK(f.scheduler.diagnostics().readyResponses == 1 && f.dispatch(3, lifecycle) == 0);
    CHECK(f.dispatch(0, requester) == 1 && f.dispatch(2, subscriber) == 1 && notifications == 1);
    CHECK(f.scheduler.diagnostics().pendingExecutionIntents == 1 && f.dispatch(3, lifecycle) == 0);
    auto permit = f.acquire(0, intent.token);
    CHECK(permit && f.scheduler.diagnostics().queue.occupancy == 1);
    CHECK(f.scheduler.lifecycleState() == LifecycleState::Draining && f.dispatch(3, lifecycle) == 0);
    permit.reset();
    CHECK(f.scheduler.lifecycleState() == LifecycleState::Quiescent && takeHints(f.tasks[3], portMAX_DELAY) > 0);
    CHECK(f.dispatch(3, lifecycle) == 1 && lifecycleCallbacks == 1 && f.dispatch(0, requester) == 1);
    CHECK((replies == std::vector<EventScheduler::CorrelationId>{ordinary.correlationId, restart.correlationId}));
    CHECK(f.scheduler.lifecycleState() == LifecycleState::Quiescent && f.lifetime.destroyed == 4);
    CHECK(f.scheduler.abortLifecycle(restart.correlationId) && f.scheduler.lifecycleState() == LifecycleState::Running);
    f.checkRecovered();
}

void restartRejectsStagedNotification() {
    Fixture f;
    const auto consumer = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    f.notification(1, {}, {consumer});
    configureLifecycle(f, handler, LifecycleMode::Restart);
    f.freeze();
    Gate constructing, resume;
    auto staged = runTask(f.tasks[2], [&] {
        return f.scheduler.publish<GatedPayload>(1, f.lifetime, 1, &constructing, &resume);
    });
    constructing.wait();
    CHECK(f.scheduler.diagnostics().stagedOrdinaryAdmissions == 1);
    const auto lifecycle = f.scheduler.request<TestPayload, TestPayload>(consumer, LifecycleRequestTopic, TestPayload{2});
    CHECK(lifecycle.admission == Admission::Accepted && f.scheduler.lifecycleState() == LifecycleState::Draining);
    const auto waiting = f.scheduler.diagnostics();
    CHECK(waiting.stagedOrdinaryAdmissions == 1 && waiting.queue.ordinaryReservations == 1 &&
          waiting.activeOrdinaryDeliveries == 0 && waiting.reservedResponses == 1);
    CHECK(f.dispatch(1, handler) == 0);
    resume.open();
    CHECK(await(staged) == Admission::LifecycleBlocked);
    CHECK(f.lifetime.destroyed == 1 && f.scheduler.lifecycleState() == LifecycleState::Quiescent);
    CHECK(!f.scheduler.diagnostics().stagedOrdinaryAdmissions && f.scheduler.diagnostics().queue.occupancy == 1);
    f.listeners[1].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == lifecycle.correlationId && context.complete(Completion::Success));
    };
    f.listeners[0].notification = [](const NotificationContext&) { CHECK(false); };
    unsigned replies = 0;
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.correlationId() == lifecycle.correlationId && context.status() == Completion::Success);
        ++replies;
    };
    CHECK(f.dispatch(1, handler) == 1 && f.dispatch(0, consumer) == 1 && replies == 1);
    CHECK(f.scheduler.abortLifecycle(lifecycle.correlationId));
    f.checkRecovered();
}

void restartRejectsStagedRequest() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    f.request(1, requestPolicy(2), handler);
    configureLifecycle(f, handler, LifecycleMode::Restart);
    f.freeze();
    Gate constructing, resume;
    auto staged = runTask(f.tasks[2], [&] {
        return f.scheduler.request<GatedPayload, TestPayload>(requester, 1, f.lifetime, 3, &constructing, &resume);
    });
    constructing.wait();
    const auto restart = f.scheduler.request<TestPayload, TestPayload>(requester, LifecycleRequestTopic, TestPayload{4});
    CHECK(restart.admission == Admission::Accepted);
    const auto waiting = f.scheduler.diagnostics();
    CHECK(waiting.lifecycleState == LifecycleState::Draining && waiting.stagedOrdinaryAdmissions == 1 &&
          waiting.queue.ordinaryReservations == 1 && waiting.reservedResponses == 2 && waiting.payload.inUse == 4);
    CHECK(f.dispatch(1, handler) == 0);
    resume.open();
    const auto rejected = await(staged);
    CHECK(rejected.admission == Admission::LifecycleBlocked && rejected.correlationId == InvalidCorrelation);
    const auto ready = f.scheduler.diagnostics();
    CHECK(ready.lifecycleState == LifecycleState::Quiescent && ready.reservedResponses == 1 &&
          !ready.readyResponses && !ready.stagedOrdinaryAdmissions && !ready.queue.ordinaryReservations &&
          ready.payload.inUse == 2 && f.lifetime.destroyed == 1);
    f.listeners[1].request = [&](RequestContext& context) {
        CHECK(context.topic() == LifecycleRequestTopic && context.correlationId() == restart.correlationId);
        CHECK(context.complete(Completion::Success));
    };
    unsigned replies = 0;
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.correlationId() == restart.correlationId && context.status() == Completion::Success);
        ++replies;
    };
    CHECK(f.dispatch(1, handler) == 1 && f.dispatch(0, requester) == 1 && replies == 1);
    CHECK(f.scheduler.abortLifecycle(restart.correlationId));
    f.checkRecovered();
}

void factoryCancelPending() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    const auto lifecycleHandler = f.addConsumer(2, 2);
    f.notification(3, {}, {handler});
    f.request(1, requestPolicy(2), handler);
    configureLifecycle(f, lifecycleHandler, LifecycleMode::FactoryReset);
    f.freeze();
    const auto blocker = f.requestExecution(0, requester, 9);
    auto held = f.acquire(0, blocker.token);
    CHECK(held);
    const auto published = f.scheduler.request<TestPayload, TrackedPayload>(requester, 1, TestPayload{2});
    CHECK(published.admission == Admission::Accepted);
    unsigned ordinaryCallbacks = 0;
    f.listeners[1].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == published.correlationId && ++ordinaryCallbacks == 1);
        CHECK(context.complete<TrackedPayload>(Completion::Success, f.lifetime, 19));
    };
    CHECK(f.dispatch(1, handler) == 1 && f.scheduler.diagnostics().readyResponses == 1);
    const auto pending = f.scheduler.request<TrackedPayload, TestPayload>(requester, 1, f.lifetime, 20);
    const auto pendingIntent = f.requestExecution(0, requester, 10);
    CHECK(pending.admission == Admission::Accepted && pendingIntent.admission == Admission::Accepted);
    CHECK(f.scheduler.publish<TrackedPayload>(3, f.lifetime, 21) == Admission::Accepted);
    const auto reset = f.scheduler.request<TestPayload, TestPayload>(requester, LifecycleRequestTopic, TestPayload{22});
    CHECK(reset.admission == Admission::Accepted);
    const auto cancelling = f.scheduler.diagnostics();
    CHECK(cancelling.lifecycleState == LifecycleState::Cancelling && cancelling.lifecycleMode == LifecycleMode::FactoryReset);
    CHECK(cancelling.lifecycleCorrelation == reset.correlationId && cancelling.readyResponses == 2 &&
          cancelling.reservedResponses == 1 && cancelling.queue.occupancy == 1);
    CHECK(cancelling.cancelledExecutions == 1 && !cancelling.pendingExecutionIntents &&
          !cancelling.cancellationCleanups && f.lifetime.destroyed == 2);
    CHECK(!f.acquire(0, pendingIntent.token) && f.dispatch(2, lifecycleHandler) == 0);
    CHECK(f.scheduler.publish<TestPayload>(3, TestPayload{3}) == Admission::LifecycleBlocked);
    CHECK(f.requestExecution(0, requester, 11).admission == Admission::LifecycleBlocked);
    CHECK((f.scheduler.request<TestPayload, TestPayload>(requester, 1, TestPayload{4}).admission ==
           Admission::LifecycleBlocked));
    f.listeners[1].notification = [](const NotificationContext&) { CHECK(false); };
    std::vector<EventScheduler::CorrelationId> replies;
    f.listeners[0].response = [&](ResponseContext& context) {
        if (context.correlationId() == published.correlationId) {
            CHECK(context.status() == Completion::Success && context.get<TrackedPayload>() &&
                  context.get<TrackedPayload>()->value == 19);
        } else if (context.correlationId() == pending.correlationId) {
            CHECK(context.status() == Completion::Cancelled && !context.get<TestPayload>());
        } else {
            CHECK(context.correlationId() == reset.correlationId && context.status() == Completion::Success);
        }
        replies.push_back(context.correlationId());
    };
    CHECK(f.dispatch(0, requester) == 2 && f.lifetime.destroyed == 3);
    CHECK(f.scheduler.lifecycleState() == LifecycleState::Cancelling && f.dispatch(2, lifecycleHandler) == 0);
    held.reset();
    CHECK(f.scheduler.lifecycleState() == LifecycleState::Quiescent);
    f.listeners[2].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == reset.correlationId && context.complete(Completion::Success));
    };
    CHECK(f.dispatch(2, lifecycleHandler) == 1 && f.dispatch(0, requester) == 1 && ordinaryCallbacks == 1);
    CHECK((replies == std::vector<EventScheduler::CorrelationId>{published.correlationId, pending.correlationId,
                                                               reset.correlationId}));
    CHECK(f.scheduler.abortLifecycle(reset.correlationId));
    f.checkRecovered();
}

void factoryAllowsActiveRequest() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    const auto lifecycleHandler = f.addConsumer(2, 2);
    f.request(1, requestPolicy(2, QueuePriority::Normal, 6), handler);
    configureLifecycle(f, lifecycleHandler, LifecycleMode::FactoryReset);
    f.freeze();
    const auto ordinary = f.scheduler.request<TrackedPayload, TestPayload>(requester, 1, f.lifetime, 20);
    CHECK(ordinary.admission == Admission::Accepted);
    Gate entered, resume;
    f.listeners[1].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == ordinary.correlationId && context.get<TrackedPayload>() &&
              context.get<TrackedPayload>()->value == 20);
        entered.open();
        resume.wait();
        CHECK(f.scheduler.lifecycleState() == LifecycleState::Cancelling && context.complete(Completion::Success));
    };
    auto active = runTask(f.tasks[1], [&] { return f.dispatch(1, handler); });
    entered.wait();
    const auto reset = f.scheduler.request<TestPayload, TestPayload>(requester, LifecycleRequestTopic, TestPayload{1});
    CHECK(reset.admission == Admission::Accepted);
    const auto state = f.scheduler.diagnostics();
    CHECK(state.lifecycleState == LifecycleState::Cancelling && state.activeOrdinaryDeliveries == 1);
    CHECK(state.reservedResponses == 2 && state.queue.occupancy == 1 && state.execution.activeOperation == 6);
    CHECK(f.dispatch(2, lifecycleHandler) == 0 && f.lifetime.destroyed == 0);
    resume.open();
    CHECK(await(active) == 1 && f.lifetime.destroyed == 1);
    CHECK(f.scheduler.lifecycleState() == LifecycleState::Cancelling && f.scheduler.diagnostics().readyResponses == 1);
    std::vector<EventScheduler::CorrelationId> replies;
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.status() == Completion::Success);
        replies.push_back(context.correlationId());
    };
    CHECK(f.dispatch(0, requester) == 1 && f.scheduler.lifecycleState() == LifecycleState::Quiescent);
    f.listeners[2].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == reset.correlationId && context.complete(Completion::Success));
    };
    CHECK(f.dispatch(2, lifecycleHandler) == 1 && f.dispatch(0, requester) == 1);
    CHECK((replies == std::vector<EventScheduler::CorrelationId>{ordinary.correlationId, reset.correlationId}));
    CHECK(f.scheduler.abortLifecycle(reset.correlationId));
    f.checkRecovered();
}

void barrierActiveNotification() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto subscriber = f.addConsumer(1, 1);
    const auto handler = f.addConsumer(2, 2);
    f.notification(1, {}, {subscriber});
    configureLifecycle(f, handler, LifecycleMode::Restart);
    f.freeze();
    Gate entered, resume;
    f.listeners[1].notification = [&](const NotificationContext& context) {
        const auto* payload = context.get<TrackedPayload>();
        CHECK(payload && payload->value == 31);
        entered.open();
        resume.wait();
        CHECK(payload->value == 31 && f.lifetime.destroyed == 0);
    };
    CHECK(f.scheduler.publish<TrackedPayload>(1, f.lifetime, 31) == Admission::Accepted);
    auto active = runTask(f.tasks[1], [&] { return f.dispatch(1, subscriber); });
    entered.wait();
    const auto lifecycle = f.scheduler.request<TestPayload, TestPayload>(requester, LifecycleRequestTopic, TestPayload{1});
    CHECK(lifecycle.admission == Admission::Accepted);
    const auto state = f.scheduler.diagnostics();
    CHECK(state.lifecycleState == LifecycleState::Draining && state.activeOrdinaryDeliveries == 1 &&
          state.queue.occupancy == 1 && !state.stagedOrdinaryAdmissions && !state.cancellationCleanups);
    CHECK(state.reservedResponses == 1 && !state.readyResponses && state.execution.activeOperation == 0);
    CHECK(f.dispatch(2, handler) == 0);
    resume.open();
    CHECK(await(active) == 1 && f.lifetime.destroyed == 1);
    CHECK(f.scheduler.lifecycleState() == LifecycleState::Quiescent);
    f.listeners[2].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == lifecycle.correlationId && context.complete(Completion::Success));
    };
    unsigned replies = 0;
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.correlationId() == lifecycle.correlationId && context.status() == Completion::Success);
        ++replies;
    };
    CHECK(f.dispatch(2, handler) == 1 && f.dispatch(0, requester) == 1 && replies == 1);
    CHECK(f.scheduler.abortLifecycle(lifecycle.correlationId));
    f.checkRecovered();
}

void barrierActiveResponse() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    const auto lifecycleHandler = f.addConsumer(2, 2);
    f.request(1, requestPolicy(2), handler);
    configureLifecycle(f, lifecycleHandler, LifecycleMode::Restart, 9);
    f.freeze();
    const auto ordinary = f.scheduler.request<TestPayload, TrackedPayload>(requester, 1, TestPayload{1});
    CHECK(ordinary.admission == Admission::Accepted);
    f.listeners[1].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == ordinary.correlationId);
        CHECK(context.complete<TrackedPayload>(Completion::Success, f.lifetime, 32));
    };
    CHECK(f.dispatch(1, handler) == 1 && f.scheduler.diagnostics().readyResponses == 1);
    const auto lifecycle = f.scheduler.request<TestPayload, TestPayload>(requester, LifecycleRequestTopic, TestPayload{2});
    CHECK(lifecycle.admission == Admission::Accepted);
    const auto ready = f.scheduler.diagnostics();
    CHECK(ready.lifecycleState == LifecycleState::Draining && ready.activeOrdinaryDeliveries == 0 &&
          ready.readyResponses == 1 && ready.reservedResponses == 1 && ready.queue.occupancy == 1);
    CHECK(f.dispatch(2, lifecycleHandler) == 0);
    Gate entered, resume;
    f.listeners[0].response = [&](ResponseContext& context) {
        const auto* payload = context.get<TrackedPayload>();
        CHECK(context.correlationId() == ordinary.correlationId && payload && payload->value == 32);
        entered.open();
        resume.wait();
        CHECK(payload->value == 32 && f.lifetime.destroyed == 0);
    };
    auto active = runTask(f.tasks[0], [&] { return f.dispatch(0, requester); });
    entered.wait();
    const auto state = f.scheduler.diagnostics();
    CHECK(state.lifecycleState == LifecycleState::Draining && state.activeOrdinaryDeliveries == 1);
    CHECK(state.freeResponses == 7 && state.reservedResponses == 1 && !state.deliveringResponses &&
          !state.readyResponses && state.queue.occupancy == 1);
    CHECK(state.payload.inUse == 3 && f.dispatch(2, lifecycleHandler) == 0);
    resume.open();
    CHECK(await(active) == 1 && f.lifetime.destroyed == 1 && f.scheduler.lifecycleState() == LifecycleState::Quiescent);
    f.listeners[2].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == lifecycle.correlationId &&
              f.scheduler.diagnostics().execution.activeOperation == 9 && context.complete(Completion::Success));
    };
    unsigned replies = 0;
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.correlationId() == lifecycle.correlationId && context.status() == Completion::Success);
        CHECK(f.scheduler.diagnostics().execution.activeOperation == 0);
        ++replies;
    };
    CHECK(f.dispatch(2, lifecycleHandler) == 1 && f.dispatch(0, requester) == 1 && replies == 1);
    CHECK(f.scheduler.abortLifecycle(lifecycle.correlationId));
    f.checkRecovered();
}

struct GatedDestructionPayload {
    GatedDestructionPayload(PayloadLifetime& lifetime, Gate& entered, Gate& resume, std::atomic<bool>& timedOut) noexcept
        : lifetime(lifetime), entered(entered), resume(resume), timedOut(timedOut) {
        ++lifetime.constructed;
    }
    ~GatedDestructionPayload() {
        entered.open();
        timedOut.store(!resume.waitForOpen());
        ++lifetime.destroyed;
    }
    GatedDestructionPayload(const GatedDestructionPayload&) = delete;
    GatedDestructionPayload& operator=(const GatedDestructionPayload&) = delete;

    PayloadLifetime& lifetime;
    Gate& entered;
    Gate& resume;
    std::atomic<bool>& timedOut;
};

void barrierCancellationCleanup() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    f.notification(1, {}, {requester});
    configureLifecycle(f, handler, LifecycleMode::FactoryReset);
    f.freeze();
    Gate destroying, resume;
    std::atomic<bool> timedOut{false};
    CHECK(f.scheduler.publish<GatedDestructionPayload>(1, f.lifetime, destroying, resume, timedOut) ==
          Admission::Accepted);
    auto accepting = runTask(f.tasks[2], [&] {
        return f.scheduler.request<TestPayload, TestPayload>(requester, LifecycleRequestTopic, TestPayload{1});
    });
    destroying.wait();
    const auto state = f.scheduler.diagnostics();
    CHECK(state.lifecycleState == LifecycleState::Cancelling && state.cancellationCleanups == 1);
    CHECK(state.queue.occupancy == 1 && !state.activeOrdinaryDeliveries && !state.stagedOrdinaryAdmissions);
    CHECK(state.reservedResponses == 1 && state.execution.activeOperation == 0 && f.lifetime.destroyed == 0);
    CHECK(f.dispatch(1, handler) == 0);
    resume.open();
    const auto lifecycle = await(accepting);
    CHECK(!timedOut && lifecycle.admission == Admission::Accepted && lifecycle.correlationId == state.lifecycleCorrelation);
    CHECK(f.lifetime.destroyed == 1 && f.scheduler.lifecycleState() == LifecycleState::Quiescent);
    CHECK(!f.scheduler.diagnostics().cancellationCleanups);
    f.listeners[1].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == lifecycle.correlationId && context.complete(Completion::Success));
    };
    unsigned replies = 0;
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.correlationId() == lifecycle.correlationId && context.status() == Completion::Success);
        ++replies;
    };
    CHECK(f.dispatch(1, handler) == 1 && f.dispatch(0, requester) == 1 && replies == 1);
    CHECK(f.scheduler.abortLifecycle(lifecycle.correlationId));
    f.checkRecovered();
}

void barrierEvictionCleanupR05() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    f.notification(1, {QueuePriority::Low, true}, {requester});
    configureLifecycle(f, handler, LifecycleMode::FactoryReset, 8);
    f.freeze();
    Gate destroying, resume;
    std::atomic<bool> timedOut{false};
    CHECK(f.scheduler.publish<GatedDestructionPayload>(1, f.lifetime, destroying, resume, timedOut) ==
          Admission::Accepted);
    const auto intents = fillIntents(f, requester, 62);
    CHECK(intents.size() == 62 && f.scheduler.diagnostics().queue.occupancy == 63);
    auto evicting = runTask(f.tasks[0], [&] {
        return f.scheduler.requestExecution(requester, 6, QueuePriority::High);
    });
    destroying.wait();
    const auto displaced = f.scheduler.diagnostics();
    CHECK(displaced.queue.occupancy == 63 && displaced.queue.evictions == 1 &&
          displaced.pendingExecutionIntents == 63 && displaced.stagedOrdinaryAdmissions == 1);
    const auto reset = f.scheduler.request<TestPayload, TestPayload>(requester, LifecycleRequestTopic, TestPayload{2});
    CHECK(reset.admission == Admission::Accepted);
    const auto held = f.scheduler.diagnostics();
    CHECK(held.lifecycleState == LifecycleState::Cancelling && held.lifecycleCorrelation == reset.correlationId);
    CHECK(held.queue.occupancy == 1 && held.cancelledExecutions == 63 && !held.pendingExecutionIntents);
    CHECK(held.stagedOrdinaryAdmissions == 1 && !held.cancellationCleanups && !held.activeOrdinaryDeliveries &&
          held.reservedResponses == 1 && held.execution.activeOperation == 0 && f.lifetime.destroyed == 0);
    CHECK(f.dispatch(1, handler) == 0);
    resume.open();
    const auto evicted = await(evicting);
    CHECK(!timedOut && evicted.admission == Admission::Accepted && evicted.token);
    CHECK(f.lifetime.destroyed == 1 && f.scheduler.lifecycleState() == LifecycleState::Quiescent);
    CHECK(!f.scheduler.diagnostics().stagedOrdinaryAdmissions && !f.acquire(0, evicted.token));
    {
        TaskScope current(f.tasks[0]);
        CHECK(!f.scheduler.cancelExecution(evicted.token));
    }
    CHECK(takeHints(f.tasks[1], portMAX_DELAY) > 0);
    unsigned replies = 0;
    f.listeners[1].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == reset.correlationId && f.scheduler.diagnostics().execution.activeOperation == 8);
        CHECK(context.complete(Completion::Success));
    };
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.correlationId() == reset.correlationId && context.status() == Completion::Success);
        CHECK(f.scheduler.diagnostics().execution.activeOperation == 0);
        ++replies;
    };
    CHECK(f.dispatch(1, handler) == 1 && f.dispatch(0, requester) == 1 && replies == 1);
    CHECK(f.scheduler.abortLifecycle(reset.correlationId));
    f.checkRecovered();
}

void abortDrainingAndResubmit() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    f.notification(1, {}, {handler});
    configureLifecycle(f, handler, LifecycleMode::Restart);
    f.freeze();
    CHECK(!f.scheduler.abortLifecycle(InvalidCorrelation) && !f.scheduler.abortLifecycle(123));
    CHECK(f.scheduler.publish<TrackedPayload>(1, f.lifetime, 41) == Admission::Accepted);
    const auto aborted = f.scheduler.request<TestPayload, TestPayload>(requester, LifecycleRequestTopic, TestPayload{1});
    CHECK(aborted.admission == Admission::Accepted && f.scheduler.lifecycleState() == LifecycleState::Draining);
    CHECK(!f.scheduler.abortLifecycle(aborted.correlationId + 1));
    CHECK(f.scheduler.abortLifecycle(aborted.correlationId));
    const auto recovering = f.scheduler.diagnostics();
    CHECK(recovering.lifecycleState == LifecycleState::Draining && recovering.lifecycleRecovering &&
          recovering.queue.occupancy == 1 && recovering.readyResponses == 1);
    CHECK(recovering.payload.inUse == 1 && f.lifetime.destroyed == 0);

    std::vector<EventScheduler::CorrelationId> replies;
    unsigned notices = 0, lifecycleCalls = 0;
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.topic() == LifecycleResponseTopic && !context.get<TestPayload>());
        if (context.correlationId() == aborted.correlationId) {
            const auto inside = f.scheduler.diagnostics();
            CHECK(context.status() == Completion::Cancelled && inside.lifecycleRecovering &&
                  inside.lifecycleState == LifecycleState::Draining && inside.activeLifecycleDeliveries == 1 &&
                  inside.freeResponses == ResponseRecord::Capacity);
        } else {
            CHECK(context.status() == Completion::Success);
        }
        replies.push_back(context.correlationId());
    };
    f.listeners[1].notification = [&](const NotificationContext& context) {
        const auto* payload = context.get<TrackedPayload>();
        CHECK(context.topic() == 1 && payload && payload->value == 41 + notices);
        ++notices;
    };
    f.listeners[1].request = [&](RequestContext& context) {
        CHECK(context.correlationId() != aborted.correlationId && context.complete(Completion::Success));
        ++lifecycleCalls;
    };
    CHECK(f.dispatch(1, handler) == 0 && f.dispatch(0, requester) == 1);
    CHECK(f.scheduler.lifecycleState() == LifecycleState::Running && !f.scheduler.abortLifecycle(aborted.correlationId));
    CHECK(f.scheduler.publish<TrackedPayload>(1, f.lifetime, 42) == Admission::Accepted);
    CHECK(f.dispatch(1, handler) == 2 && notices == 2 && f.lifetime.destroyed == 2);
    const auto next = f.scheduler.request<TestPayload, TestPayload>(requester, LifecycleRequestTopic, TestPayload{2});
    CHECK(next.admission == Admission::Accepted && next.correlationId > aborted.correlationId);
    CHECK(f.dispatch(1, handler) == 1 && f.dispatch(0, requester) == 1 && lifecycleCalls == 1);
    CHECK((replies == std::vector<EventScheduler::CorrelationId>{aborted.correlationId, next.correlationId}));
    CHECK(f.scheduler.abortLifecycle(next.correlationId) && f.scheduler.lifecycleState() == LifecycleState::Running);
    f.checkRecovered();
}

void abortCancellingWithCleanup() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    f.notification(1, {}, {handler});
    configureLifecycle(f, handler, LifecycleMode::FactoryReset);
    f.freeze();
    Gate destroying, resume;
    std::atomic<bool> timedOut{false};
    CHECK(f.scheduler.publish<GatedDestructionPayload>(1, f.lifetime, destroying, resume, timedOut) ==
          Admission::Accepted);
    auto accepting = runTask(f.tasks[2], [&] {
        return f.scheduler.request<TestPayload, TestPayload>(requester, LifecycleRequestTopic, TestPayload{1});
    });
    destroying.wait();
    const auto cancelling = f.scheduler.diagnostics();
    const auto correlation = cancelling.lifecycleCorrelation;
    CHECK(cancelling.lifecycleState == LifecycleState::Cancelling && cancelling.cancellationCleanups == 1 &&
          correlation != InvalidCorrelation);
    CHECK(f.scheduler.abortLifecycle(correlation));
    const auto recovering = f.scheduler.diagnostics();
    CHECK(recovering.lifecycleState == LifecycleState::Cancelling && recovering.lifecycleRecovering &&
          recovering.readyResponses == 1 && recovering.queue.occupancy == 0 && recovering.cancellationCleanups == 1);
    f.listeners[1].request = [](RequestContext&) { CHECK(false); };
    f.listeners[1].notification = [](const NotificationContext&) { CHECK(false); };
    unsigned replies = 0;
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.correlationId() == correlation && context.status() == Completion::Cancelled &&
              !context.get<TestPayload>());
        ++replies;
    };
    CHECK(f.dispatch(1, handler) == 0 && f.dispatch(0, requester) == 1 && replies == 1);
    CHECK(f.scheduler.lifecycleState() == LifecycleState::Cancelling && f.lifetime.destroyed == 0);
    resume.open();
    const auto accepted = await(accepting);
    CHECK(!timedOut && accepted.admission == Admission::Accepted && accepted.correlationId == correlation);
    CHECK(f.scheduler.lifecycleState() == LifecycleState::Running && f.lifetime.destroyed == 1);
    CHECK(f.dispatch(1, handler) == 0 && f.dispatch(0, requester) == 0 && replies == 1);
    f.checkRecovered();
}

void abortActiveProtectedCallback() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    configureLifecycle(f, handler, LifecycleMode::Restart, 12);
    f.freeze();
    const auto accepted = f.scheduler.request<TrackedPayload, TrackedPayload>(
        requester, LifecycleRequestTopic, f.lifetime, 54);
    CHECK(accepted.admission == Admission::Accepted && f.scheduler.lifecycleState() == LifecycleState::Quiescent);
    Gate entered, resume;
    f.listeners[1].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == accepted.correlationId && context.get<TrackedPayload>() &&
              context.get<TrackedPayload>()->value == 54);
        entered.open();
        resume.wait();
        CHECK(f.scheduler.diagnostics().execution.activeOperation == 12);
        CHECK(context.complete<TrackedPayload>(Completion::Success, f.lifetime, 55));
    };
    auto active = runTask(f.tasks[1], [&] { return f.dispatch(1, handler); });
    entered.wait();
    CHECK(f.scheduler.abortLifecycle(accepted.correlationId));
    const auto holding = f.scheduler.diagnostics();
    CHECK(holding.lifecycleState == LifecycleState::Quiescent && holding.lifecycleRecovering &&
          holding.activeLifecycleDeliveries == 1 && holding.reservedResponses == 1 && !holding.readyResponses);
    CHECK(holding.execution.activeOperation == 12 && f.lifetime.destroyed == 0 && f.dispatch(0, requester) == 0);
    resume.open();
    CHECK(await(active) == 1 && f.lifetime.constructed == 2 && f.lifetime.destroyed == 2);
    CHECK(f.scheduler.lifecycleState() == LifecycleState::Quiescent && f.scheduler.diagnostics().readyResponses == 1);
    unsigned replies = 0;
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.correlationId() == accepted.correlationId && context.status() == Completion::Cancelled);
        CHECK(!context.get<TrackedPayload>() && f.scheduler.diagnostics().execution.activeOperation == 0);
        ++replies;
    };
    CHECK(f.dispatch(0, requester) == 1 && f.dispatch(0, requester) == 0 && replies == 1);
    CHECK(f.scheduler.lifecycleState() == LifecycleState::Running);
    f.checkRecovered();
}

void recoverAfterFailedPreparation() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    f.notification(1, {}, {handler});
    configureLifecycle(f, handler, LifecycleMode::Restart);
    f.freeze();
    auto previous = InvalidCorrelation;
    unsigned replies = 0, notices = 0;
    f.listeners[1].notification = [&](const NotificationContext& context) {
        CHECK(context.topic() == 1);
        ++notices;
    };
    for (const bool missing : {false, true}) {
        const auto accepted = f.scheduler.request<TestPayload, TestPayload>(requester, LifecycleRequestTopic, TestPayload{1});
        CHECK(accepted.admission == Admission::Accepted && accepted.correlationId > previous);
        previous = accepted.correlationId;
        f.listeners[1].request = [&, missing](RequestContext& context) {
            CHECK(context.correlationId() == previous);
            if (!missing) {
                CHECK(context.complete(Completion::Failed));
            }
        };
        f.listeners[0].response = [&, missing](ResponseContext& context) {
            CHECK(context.correlationId() == previous &&
                  context.status() == (missing ? Completion::InternalError : Completion::Failed));
            CHECK(!context.get<TestPayload>() && f.scheduler.diagnostics().lifecycleRecovering);
            ++replies;
        };
        CHECK(f.dispatch(1, handler) == 1);
        CHECK(f.scheduler.lifecycleState() == LifecycleState::Quiescent && f.scheduler.diagnostics().readyResponses == 1);
        CHECK(f.dispatch(0, requester) == 1 && f.dispatch(0, requester) == 0);
        CHECK(f.scheduler.lifecycleState() == LifecycleState::Running && !f.scheduler.abortLifecycle(previous));
        CHECK(f.scheduler.publish<TestPayload>(1, TestPayload{2}) == Admission::Accepted && f.dispatch(1, handler) == 1);
        f.checkRecovered();
    }
    CHECK(replies == 2 && notices == 2);
}

void abortAfterPublishedResponse() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    configureLifecycle(f, handler, LifecycleMode::Restart);
    f.freeze();
    const auto accepted = f.scheduler.request<TestPayload, TrackedPayload>(requester, LifecycleRequestTopic, TestPayload{1});
    CHECK(accepted.admission == Admission::Accepted);
    f.listeners[1].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == accepted.correlationId &&
              context.complete<TrackedPayload>(Completion::Success, f.lifetime, 91));
    };
    CHECK(f.dispatch(1, handler) == 1 && f.scheduler.diagnostics().readyResponses == 1);
    CHECK(f.scheduler.abortLifecycle(accepted.correlationId) && f.scheduler.diagnostics().readyResponses == 1);
    Gate entered, resume;
    f.listeners[0].response = [&](ResponseContext& context) {
        const auto* payload = context.get<TrackedPayload>();
        CHECK(context.correlationId() == accepted.correlationId && context.status() == Completion::Success);
        CHECK(payload && payload->value == 91);
        entered.open();
        resume.wait();
        CHECK(payload->value == 91 && f.lifetime.destroyed == 0);
    };
    auto active = runTask(f.tasks[0], [&] { return f.dispatch(0, requester); });
    entered.wait();
    const auto held = f.scheduler.diagnostics();
    CHECK(held.lifecycleState == LifecycleState::Quiescent && held.lifecycleRecovering &&
          held.activeLifecycleDeliveries == 1 && held.freeResponses == ResponseRecord::Capacity &&
          held.payload.inUse == 1 && !held.readyResponses);
    CHECK(f.scheduler.abortLifecycle(accepted.correlationId) && f.scheduler.lifecycleState() == LifecycleState::Quiescent);
    resume.open();
    CHECK(await(active) == 1 && f.lifetime.destroyed == 1);
    CHECK(f.scheduler.lifecycleState() == LifecycleState::Running && !f.scheduler.abortLifecycle(accepted.correlationId));
    CHECK(f.dispatch(0, requester) == 0);
    f.checkRecovered();
}

void queueAndPayloadAccounting() {
    Fixture f;
    const auto consumer = f.addConsumer(0, 0);
    f.notification(1, {QueuePriority::Low, true}, {consumer});
    f.notification(2, {QueuePriority::High, false}, {consumer});
    f.freeze();
    Gate constructing, resume;
    auto admission = runTask(f.tasks[1], [&] {
        return f.scheduler.publish<GatedPayload>(1, f.lifetime, 1, &constructing, &resume);
    });
    constructing.wait();
    const auto staged = f.scheduler.diagnostics();
    CHECK(staged.queue.occupancy == 1 && staged.queue.ordinaryReservations == 1 &&
          staged.queue.peakOccupancy == 1 && staged.stagedOrdinaryAdmissions == 1);
    CHECK(staged.payload.inUse == 1 && staged.payload.peakInUse == 1);
    const bool inlineExpected = MATRIX_PAYLOAD_SMALL_FAST_PATH &&
                               sizeof(GatedPayload) <= MATRIX_PAYLOAD_INLINE_CAPACITY;
    CHECK(staged.payload.inlineStorage.inUse == (inlineExpected ? 1 : 0));
    CHECK(staged.payload.backendStorage.inUse == (inlineExpected ? 0 : 1));
    resume.open();
    CHECK(await(admission) == Admission::Accepted);
    CHECK(f.scheduler.publish<GatedPayload>(1, f.lifetime, 2) == Admission::Accepted);
    const auto replaced = f.scheduler.diagnostics();
    CHECK(replaced.queue.occupancy == 1 && !replaced.queue.ordinaryReservations &&
          !replaced.stagedOrdinaryAdmissions && replaced.queue.replacements == 1);
    CHECK(replaced.payload.inUse == 1 && replaced.payload.peakInUse == 2 && f.lifetime.destroyed == 1);
    const auto intents = fillIntents(f, consumer, 62);
    const auto full = f.scheduler.diagnostics();
    CHECK(full.queue.occupancy == 63 && full.queue.peakOccupancy == 63 && full.pendingExecutionIntents == 62);
    CHECK(f.scheduler.publish<TestPayload>(2, TestPayload{3}) == Admission::Accepted);
    const auto evicted = f.scheduler.diagnostics();
    CHECK(evicted.queue.occupancy == 63 && evicted.queue.evictions == 1 && f.lifetime.destroyed == 2);
    CHECK(f.scheduler.publish<TestPayload>(2, TestPayload{4}) == Admission::QueueFull);
    const auto rejected = f.scheduler.diagnostics();
    CHECK(rejected.queue.admissionRejections > evicted.queue.admissionRejections);
    cancelIntents(f, intents);
    CHECK(f.dispatch(0, consumer) == 1);
    f.checkRecovered();
    const auto after = f.scheduler.diagnostics();
    CHECK(after.queue.replacements == 1 && after.queue.evictions == 1 && after.queue.peakOccupancy == 63 &&
          after.queue.admissionRejections == rejected.queue.admissionRejections);
    CHECK(after.payload.peakInUse >= replaced.payload.peakInUse);
    CHECK(after.payload.inlineStorage.allocations + after.payload.backendStorage.allocations == 3);
    CHECK(after.payload.inlineStorage.peakInUse >= replaced.payload.inlineStorage.peakInUse &&
          after.payload.backendStorage.peakInUse >= replaced.payload.backendStorage.peakInUse);
}

void responseAccounting() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    f.request(1, requestPolicy(2, QueuePriority::Normal, 5), handler);
    f.freeze();
    const auto idle = f.scheduler.diagnostics();
    CHECK(idle.freeResponses == 8 && !idle.reservedResponses && !idle.readyResponses && !idle.deliveringResponses);
    const auto accepted = f.scheduler.request<TrackedPayload, TrackedPayload>(requester, 1, f.lifetime, 17);
    CHECK(accepted.admission == Admission::Accepted);
    const auto queued = f.scheduler.diagnostics();
    CHECK(queued.freeResponses == 7 && queued.reservedResponses == 1 && !queued.readyResponses &&
          !queued.deliveringResponses && queued.queue.occupancy == 1 && queued.payload.inUse == 2);
    Gate executing, finish;
    f.listeners[1].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == accepted.correlationId && context.get<TrackedPayload>() &&
              context.get<TrackedPayload>()->value == 17);
        executing.open();
        finish.wait();
        CHECK(context.complete<TrackedPayload>(Completion::Success, f.lifetime, 18));
    };
    auto request = runTask(f.tasks[1], [&] { return f.dispatch(1, handler); });
    executing.wait();
    const auto active = f.scheduler.diagnostics();
    CHECK(active.activeOrdinaryDeliveries == 1 && !active.queue.occupancy && active.reservedResponses == 1 &&
          !active.readyResponses && !active.deliveringResponses);
    CHECK(active.execution.activeConsumer == handler && active.execution.activeOperation == 5 &&
          active.execution.completedOperations == 0);
    finish.open();
    CHECK(await(request) == 1);
    const auto ready = f.scheduler.diagnostics();
    CHECK(ready.readyResponses == 1 && ready.freeResponses == 7 && !ready.reservedResponses &&
          !ready.deliveringResponses && !ready.activeOrdinaryDeliveries && ready.payload.inUse == 1);
    CHECK(ready.execution.completedOperations == 1 && !ready.execution.activeOperation &&
          ready.execution.maxWaitMs == ready.execution.averageWaitMs &&
          ready.execution.maxHoldMs == ready.execution.averageHoldMs);
    f.listeners[0].response = [&](ResponseContext& context) {
        const auto snapshot = f.scheduler.diagnostics();
        CHECK(context.correlationId() == accepted.correlationId && context.get<TrackedPayload>() &&
              context.get<TrackedPayload>()->value == 18);
        CHECK(snapshot.freeResponses == 8 && !snapshot.deliveringResponses && !snapshot.readyResponses &&
              snapshot.activeOrdinaryDeliveries == 1 && snapshot.payload.inUse == 1);
    };
    CHECK(f.dispatch(0, requester) == 1);
    f.checkRecovered();
    const auto after = f.scheduler.diagnostics();
    CHECK(after.execution.completedOperations == 1 && after.payload.peakInUse == 2 &&
          after.execution.maxWaitMs == ready.execution.maxWaitMs &&
          after.execution.maxHoldMs == ready.execution.maxHoldMs);
}

void executionAccounting() {
    Fixture f;
    const auto consumer = f.addConsumer(0, 0);
    f.freeze();
    const auto first = f.requestExecution(0, consumer, 5);
    const auto second = f.requestExecution(0, consumer, 6);
    CHECK(first.admission == Admission::Accepted && second.admission == Admission::Accepted);
    CHECK(f.scheduler.diagnostics().pendingExecutionIntents == 2);
    CHECK(!f.acquire(0, second.token));
    auto active = f.acquire(0, first.token);
    CHECK(active && !f.acquire(0, second.token));
    auto state = f.scheduler.diagnostics();
    CHECK(state.pendingExecutionIntents == 1 && state.deferredExecutions == 2 && !state.cancelledExecutions);
    CHECK(state.execution.activeConsumer == consumer && state.execution.activeOperation == 5 &&
          !state.execution.completedOperations);
    active.reset();
    state = f.scheduler.diagnostics();
    CHECK(state.execution.completedOperations == 1 && state.execution.averageWaitMs == state.execution.maxWaitMs &&
          state.execution.averageHoldMs == state.execution.maxHoldMs);
    cancelIntents(f, {second.token});
    const auto third = f.requestExecution(0, consumer, 7);
    {
        auto last = f.acquire(0, third.token);
        CHECK(last && f.scheduler.diagnostics().execution.activeOperation == 7);
    }
    const auto recovered = f.scheduler.diagnostics();
    CHECK(recovered.deferredExecutions == 2 && recovered.cancelledExecutions == 1 &&
          recovered.queue.cancellations == 1 && recovered.execution.completedOperations == 2);
    CHECK(recovered.execution.maxWaitMs >= state.execution.maxWaitMs &&
          recovered.execution.maxHoldMs >= state.execution.maxHoldMs);
    CHECK(recovered.execution.averageWaitMs <= recovered.execution.maxWaitMs &&
          recovered.execution.averageHoldMs <= recovered.execution.maxHoldMs);
    f.checkRecovered();
}

void lifecycleAccounting() {
    Fixture f;
    const auto requester = f.addConsumer(0, 0);
    const auto handler = f.addConsumer(1, 1);
    f.notification(1, {}, {requester});
    configureLifecycle(f, handler, LifecycleMode::FactoryReset);
    f.freeze();
    Gate destroying, resume;
    std::atomic<bool> timedOut{false};
    CHECK(f.scheduler.publish<GatedDestructionPayload>(1, f.lifetime, destroying, resume, timedOut) ==
          Admission::Accepted);
    auto reset = runTask(f.tasks[2], [&] {
        return f.scheduler.request<TestPayload, TestPayload>(requester, LifecycleRequestTopic, TestPayload{1});
    });
    destroying.wait();
    const auto cancelling = f.scheduler.diagnostics();
    CHECK(cancelling.lifecycleMode == LifecycleMode::FactoryReset && cancelling.lifecycleState == LifecycleState::Cancelling &&
          cancelling.lifecycleCorrelation != InvalidCorrelation && cancelling.cancellationCleanups == 1);
    CHECK(!cancelling.stagedOrdinaryAdmissions && !cancelling.activeOrdinaryDeliveries && cancelling.reservedResponses == 1);
    resume.open();
    const auto accepted = await(reset);
    CHECK(!timedOut && accepted.admission == Admission::Accepted && accepted.correlationId == cancelling.lifecycleCorrelation);
    CHECK(f.scheduler.lifecycleState() == LifecycleState::Quiescent && !f.scheduler.diagnostics().cancellationCleanups);
    f.listeners[1].request = [&](RequestContext& context) {
        const auto state = f.scheduler.diagnostics();
        CHECK(state.activeLifecycleDeliveries == 1 && state.lifecycleCorrelation == accepted.correlationId);
        CHECK(context.correlationId() == accepted.correlationId && context.complete(Completion::Success));
    };
    CHECK(f.dispatch(1, handler) == 1 && f.dispatch(0, requester) == 1);
    CHECK(f.scheduler.abortLifecycle(accepted.correlationId));
    const auto after = f.scheduler.diagnostics();
    CHECK(after.lifecycleState == LifecycleState::Running && after.lifecycleMode == LifecycleMode::None &&
          after.lifecycleCorrelation == InvalidCorrelation && !after.lifecycleRecovering && !after.activeLifecycleDeliveries);
    CHECK(after.queue.peakOccupancy == cancelling.queue.peakOccupancy &&
          after.payload.peakInUse == cancelling.payload.peakInUse);
    f.checkRecovered();
}

struct StressPayload
{
    StressPayload(PayloadLifetime& lifetime, uint32_t id, bool reenter = false) noexcept
        : lifetime(lifetime), id(id), reenter(reenter) { ++lifetime.constructed; }
    ~StressPayload() { ++lifetime.destroyed; }

    PayloadLifetime& lifetime;
    uint32_t id;
    bool reenter;
};

struct WideStressPayload : StressPayload
{
    using StressPayload::StressPayload;
    unsigned char padding[96]{};
};

class StressRound
{
public:
    static constexpr size_t Workers = 3;
    static constexpr unsigned IntentBurst = 28;
    static constexpr unsigned InitialMixed = 9;
    static constexpr unsigned BlockedMixed = 8;
    static constexpr unsigned ProducerMixed = 100;

    StressRound(uint32_t seed, LifecycleMode mode) : seed_(seed), mode_(mode) {
        for (unsigned i = 0; i < Workers; ++i) {
            consumers_[i] = f_.addConsumer(i, i);
            rng_[i].seed(seed + 0x9E3779B9u * (i + 1));
            f_.listeners[i].notification = [this, i](const NotificationContext& context) { onNotification(i, context); };
            f_.listeners[i].request = [this, i](RequestContext& context) { onRequest(i, context); };
            f_.listeners[i].response = [this, i](ResponseContext& context) { onResponse(i, context); };
        }
        f_.notification(1, {QueuePriority::Low, false}, {consumers_[0]});
        f_.notification(2, {QueuePriority::Normal, true}, {consumers_[0], consumers_[1], consumers_[2]});
        f_.request(3, requestPolicy(4, QueuePriority::Normal, 7), consumers_[1]);
        f_.request(5, requestPolicy(6, QueuePriority::High), consumers_[2]);
        configureLifecycle(f_, consumers_[2], mode, 12);
        f_.request(42, requestPolicy(43, QueuePriority::High, 12,
                                   mode == LifecycleMode::Restart ? LifecycleMode::FactoryReset : LifecycleMode::Restart),
                   consumers_[2]);
        f_.freeze();
    }

    void run() {
        std::array<std::future<void>, Workers> threads;
        try {
            submitRequest(0, 3, true);
            submitNotice(1, false, true, false);
            for (unsigned i = 0; i < 6; ++i) {
                submitNotice(1, true, true, false);
            }
            for (unsigned i = 0; i < Workers; ++i) {
                threads[i] = runTask(f_.tasks[i], [this, i] {
                    try {
                        worker(i);
                    } catch (...) {
                        change([&] { workerFailed_ = true; });
                        throw;
                    }
                });
            }
            waitFor([&] { return producersReady_ == Workers; });
            CHECK(f_.scheduler.diagnostics().queue.occupancy == SchedulerEventQueue::OrdinaryCapacity);
            const auto initial = f_.scheduler.diagnostics().queue;
            initialReplacements_ = initial.replacements;
            initialEvictions_ = initial.evictions;
            const auto firstLifecycle = submitLifecycle(LifecycleRequestTopic, LifecycleResponseTopic, false);
            CHECK(f_.scheduler.lifecycleState() == (mode_ == LifecycleMode::Restart ? LifecycleState::Draining :
                                                                                   LifecycleState::Cancelling));
            std::mt19937 blockedRandom(seed_ ^ 0x1B56C4E9u);
            produce(blockedRandom, BlockedMixed, true);
            startService_.open();
            waitFor([&] { return terminal_.count(firstLifecycle) != 0 && idle(); });
            CHECK(f_.scheduler.lifecycleState() == LifecycleState::Quiescent);
            CHECK(f_.scheduler.abortLifecycle(firstLifecycle) && f_.scheduler.lifecycleState() == LifecycleState::Running);

            // This FIFO publication guarantees a real reentrant callback after
            // recovery, regardless of the producer interleaving.
            CHECK(submitNotice(1, false, false, true) == Admission::Accepted);
            auto producer = runTask(f_.tasks[3], [this] {
                std::mt19937 random(seed_ ^ 0xB5297A4Du);
                produce(random, ProducerMixed, false);
            });
            std::mt19937 random(seed_ ^ 0x68E31DA4u);
            produce(random, ProducerMixed, false);
            await(producer);
            waitFor([&] { return idle(); });

            // The abort races only the real scheduler wake and worker drain.
            const auto lastLifecycle = submitLifecycle(42, 43, true);
            CHECK(f_.scheduler.abortLifecycle(lastLifecycle));
            waitFor([&] { return terminal_.count(lastLifecycle) != 0 && idle() &&
                                 f_.scheduler.lifecycleState() == LifecycleState::Running; });
            stop_.store(true);
            for (auto& thread : threads) {
                CHECK(thread.wait_for(Wait + Wait) == std::future_status::ready);
                thread.get();
            }
            verify();
        } catch (...) {
            stop_.store(true);
            startService_.open();
            for (auto& thread : threads) {
                if (thread.valid()) {
                    thread.wait();
                    try {
                        thread.get();
                    } catch (const std::exception& error) {
                        std::cerr << "stress worker: " << error.what() << '\n';
                    }
                }
            }
            std::cerr << summary() << '\n';
            throw;
        }
    }

private:
    struct Notice
    {
        uint8_t expected = 0;
        uint8_t seen = 0;
        bool accepted = false;
        bool initial = false;
    };

    struct Request
    {
        Topic responseTopic;
        unsigned requester;
        uint32_t id;
        bool mayCancel;
        bool lifecycle;
    };

    struct Response
    {
        Topic topic;
        unsigned requester;
        Completion status;
        uint32_t id; // Zero for status-only responses.
    };

    struct Intent
    {
        EventScheduler::ExecutionIntentToken token;
        bool cancelFirst;
    };

    class PermitProbe
    {
    public:
        explicit PermitProbe(std::atomic<unsigned>& active) : active_(active) {
            const auto previous = active_.fetch_add(1);
            if (previous != 0) {
                --active_;
                CHECK(previous == 0);
            }
        }
        ~PermitProbe() { --active_; }
    private:
        std::atomic<unsigned>& active_;
    };

    template<class Update>
    void change(Update update) {
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            update();
            ++revision_;
        }
        changed_.notify_all();
    }

    template<class Predicate>
    void waitFor(Predicate condition) {
        const auto deadline = std::chrono::steady_clock::now() + Wait;
        std::unique_lock<std::mutex> lock(mutex_);
        while (!workerFailed_ && !condition()) {
            const auto revision = revision_;
            CHECK(changed_.wait_until(lock, deadline, [&] { return revision != revision_; }));
        }
        CHECK(!workerFailed_);
    }

    bool idle() const {
        const auto state = f_.scheduler.diagnostics();
        return !state.queue.occupancy && !state.stagedOrdinaryAdmissions && !state.activeOrdinaryDeliveries &&
               !state.activeLifecycleDeliveries && !state.cancellationCleanups && !state.payload.inUse &&
               state.freeResponses == ResponseRecord::Capacity &&
               state.execution.activeOperation == EventSchedulerTypes::NoExecutionOperation;
    }

    void account(Admission result) {
        if (result == Admission::Accepted) {
            ++acceptedOperations_;
        } else {
            CHECK(result == Admission::QueueFull || result == Admission::PayloadCapacityExhausted ||
                  result == Admission::ResponseCapacityExhausted || result == Admission::LifecycleBlocked);
            ++rejectedOperations_;
            queueFull_ += result == Admission::QueueFull;
            payloadFull_ += result == Admission::PayloadCapacityExhausted;
            lifecycleBlocked_ += result == Admission::LifecycleBlocked;
        }
    }

    Admission submitNotice(Topic topic, bool wide, bool initial, bool reenter) {
        const auto id = ++nextId_;
        const auto result = wide ? f_.scheduler.publish<WideStressPayload>(topic, f_.lifetime, id, reenter) :
                                   f_.scheduler.publish<StressPayload>(topic, f_.lifetime, id, reenter);
        change([&] {
            account(result);
            auto& notice = notices_[id];
            CHECK(result == Admission::Accepted || !notice.seen);
            notice.expected = topic == 1 ? 1 : 7;
            notice.accepted = result == Admission::Accepted;
            notice.initial = initial;
        });
        return result;
    }

    void submitRequest(unsigned requester, Topic topic, bool initial) {
        const auto id = ++nextId_;
        const auto result = f_.scheduler.request<StressPayload, StressPayload>(consumers_[requester], topic,
                                                                               f_.lifetime, id, false);
        change([&] {
            account(result.admission);
            if (result.admission == Admission::Accepted) {
                CHECK(result.correlationId != InvalidCorrelation);
                CHECK(requests_.emplace(result.correlationId,
                                        Request{static_cast<Topic>(topic + 1), requester, id,
                                                initial && mode_ == LifecycleMode::FactoryReset, false}).second);
            } else {
                CHECK(result.correlationId == InvalidCorrelation);
            }
        });
    }

    EventScheduler::CorrelationId submitLifecycle(Topic topic, Topic response, bool mayCancel) {
        const auto result = f_.scheduler.request<TestPayload, TestPayload>(consumers_[0], topic, TestPayload{1});
        change([&] {
            account(result.admission);
            CHECK(result.admission == Admission::Accepted && result.correlationId != InvalidCorrelation);
            CHECK(requests_.emplace(result.correlationId, Request{response, 0, 0, mayCancel, true}).second);
        });
        return result.correlationId;
    }

    void submitIntent(unsigned worker, bool cancelFirst) {
        auto& random = rng_[worker];
        const auto operation = static_cast<uint8_t>(20 + random() % 20);
        const auto priority = static_cast<QueuePriority>(random() % 3);
        const auto result = f_.scheduler.requestExecution(consumers_[worker], operation, priority);
        change([&] {
            account(result.admission);
            if (result.admission == Admission::Accepted) {
                CHECK(result.token);
                ++acceptedIntents_;
            } else {
                CHECK(!result.token);
            }
        });
        if (result.token) {
            intents_[worker].push_back({result.token, cancelFirst});
        }
    }

    void produce(std::mt19937& random, unsigned count, bool initial) {
        for (unsigned i = 0; i < count; ++i) {
            const auto choice = random() % 5;
            const auto requester = static_cast<unsigned>(random() % Workers);
            if (choice < 3) {
                submitNotice(choice == 0 ? 1 : 2, choice == 2, initial, false);
            } else {
                submitRequest(requester, choice == 3 ? 3 : 5, initial);
            }
        }
    }

    void worker(unsigned index) {
        produce(rng_[index], InitialMixed, true);
        for (unsigned i = 0; i < IntentBurst; ++i) {
            submitIntent(index, rng_[index]() % 4 == 0);
        }
        change([&] { ++producersReady_; });
        startService_.wait();
        while (!stop_.load()) {
            if (ulTaskNotifyTake(pdTRUE, portMAX_DELAY) == 0) {
                CHECK(stop_.load());
                break;
            }
            bool progressed;
            do {
                progressed = f_.dispatch(index, consumers_[index]) != 0;
                auto& pending = intents_[index];
                for (auto it = pending.begin(); it != pending.end();) {
                    if (it->cancelFirst && f_.scheduler.cancelExecution(it->token)) {
                        progressed = true;
                        it = pending.erase(it);
                        continue;
                    }
                    auto permit = f_.scheduler.tryAcquireExecution(it->token);
                    if (!permit) {
                        ++it;
                        continue;
                    }
                    {
                        PermitProbe active(activePermitUsers_);
                        CHECK(f_.scheduler.diagnostics().execution.activeConsumer == consumers_[index]);
                    }
                    permit.reset();
                    change([&] { ++acquiredIntents_; });
                    progressed = true;
                    it = pending.erase(it);
                }
                change([] {});
            } while (progressed && !stop_.load());
        }
    }

    void onNotification(unsigned worker, const NotificationContext& context) {
        const StressPayload* payload = context.get<StressPayload>();
        if (!payload) {
            payload = context.get<WideStressPayload>();
        }
        CHECK(payload && (context.topic() == 2 || (context.topic() == 1 && worker == 0)));
        change([&] {
            auto& notice = notices_[payload->id];
            const auto bit = static_cast<uint8_t>(1u << worker);
            CHECK((notice.seen & bit) == 0);
            notice.seen |= bit;
        });
        if (payload->reenter) {
            change([&] { ++reentrantCallbacks_; });
            submitNotice(2, false, false, false);
            submitRequest(worker, 3, false);
            submitIntent(worker, rng_[worker]() % 2 == 0);
        }
    }

    void onRequest(unsigned worker, RequestContext& context) {
        change([&] { CHECK(++requestCallbacks_[context.correlationId()] == 1); });
        if (context.topic() == LifecycleRequestTopic || context.topic() == 42) {
            PermitProbe active(activePermitUsers_);
            CHECK(worker == 2 && f_.scheduler.diagnostics().execution.activeOperation == 12);
            CHECK(context.get<TestPayload>() && context.complete(Completion::Success));
            return;
        }
        const auto* payload = context.get<StressPayload>();
        CHECK(payload);
        if (context.topic() == 3) {
            PermitProbe active(activePermitUsers_);
            CHECK(worker == 1 && f_.scheduler.diagnostics().execution.activeOperation == 7);
            CHECK(context.complete<StressPayload>(Completion::Success, f_.lifetime, payload->id, false));
        } else {
            CHECK(worker == 2 && context.topic() == 5 && context.complete(Completion::Success));
        }
    }

    void onResponse(unsigned worker, const ResponseContext& context) {
        const auto* payload = context.get<StressPayload>();
        change([&] {
            CHECK(terminal_.emplace(context.correlationId(),
                                    Response{context.topic(), worker, context.status(), payload ? payload->id : 0}).second);
        });
    }

    std::string summary() const {
        std::ostringstream out;
        const auto state = f_.scheduler.diagnostics();
        out << "ES18 seed=0x" << std::hex << seed_ << std::dec
            << " mode=" << unsigned(mode_) << " accepted=" << acceptedOperations_ << " rejected=" << rejectedOperations_
            << " queue_full=" << queueFull_ << " payload_full=" << payloadFull_ << " lifecycle_blocked=" << lifecycleBlocked_
            << " requests=" << requests_.size() << " terminals=" << terminal_.size()
            << " intents=" << acceptedIntents_ << '/' << acquiredIntents_ << '/' << state.cancelledExecutions
            << " notify_replace=" << state.queue.replacements << " evict=" << state.queue.evictions
            << " queue=" << unsigned(state.queue.occupancy) << " payload=" << state.payload.inUse
            << " lifecycle=" << unsigned(state.lifecycleState);
        return out.str();
    }

    void verify() {
        CHECK(!workerFailed_ && !activePermitUsers_.load() && queueFull_ > 0 && payloadFull_ > 0 &&
              lifecycleBlocked_ == BlockedMixed);
        CHECK(reentrantCallbacks_ == 1 && requests_.size() == terminal_.size());
        unsigned controlledRequests = 0, cancelledRequests = 0;
        for (const auto& [correlation, request] : requests_) {
            const auto found = terminal_.find(correlation);
            CHECK(found != terminal_.end());
            const auto& response = found->second;
            CHECK(response.topic == request.responseTopic && response.requester == request.requester);
            const auto callback = requestCallbacks_.find(correlation);
            if (response.status == Completion::Cancelled) {
                CHECK(request.mayCancel && response.id == 0);
                CHECK(callback == requestCallbacks_.end() || request.lifecycle);
                cancelledRequests += !request.lifecycle;
            } else {
                CHECK(response.status == Completion::Success && callback != requestCallbacks_.end() && callback->second == 1);
                CHECK(response.id == (request.responseTopic == 4 ? request.id : 0));
            }
            if (callback != requestCallbacks_.end() && (request.lifecycle || request.responseTopic == 4)) {
                ++controlledRequests;
            }
        }
        for (const auto& [correlation, callbacks] : requestCallbacks_) {
            CHECK(callbacks == 1 && requests_.count(correlation) == 1);
        }
        if (mode_ == LifecycleMode::FactoryReset) {
            CHECK(cancelledRequests >= 1);
        }
        unsigned acceptedNotices = 0, initialFactoryNotices = 0, undeliveredBeyondFactory = 0;
        for (const auto& item : notices_) {
            const auto& notice = item.second;
            if (!notice.accepted) {
                CHECK(!notice.seen);
                continue;
            }
            ++acceptedNotices;
            if (notice.initial && mode_ == LifecycleMode::FactoryReset) {
                CHECK(notice.seen == 0);
                ++initialFactoryNotices;
            } else {
                CHECK(notice.seen == 0 || notice.seen == notice.expected);
                undeliveredBeyondFactory += notice.seen == 0;
            }
        }
        const auto state = f_.scheduler.diagnostics();
        const auto displacements = state.queue.replacements + state.queue.evictions;
        const auto initialDisplacements = mode_ == LifecycleMode::FactoryReset ?
                                          initialReplacements_ + initialEvictions_ : 0;
        CHECK(initialFactoryNotices >= initialDisplacements);
        CHECK(displacements == initialDisplacements + undeliveredBeyondFactory);
        CHECK(acceptedOperations_ == acceptedNotices + requests_.size() + acceptedIntents_);
        CHECK(acceptedOperations_ + rejectedOperations_ ==
              14 + Workers * (InitialMixed + IntentBurst) + BlockedMixed + 2 * ProducerMixed);
        CHECK(acceptedIntents_ == acquiredIntents_ + state.cancelledExecutions);
        CHECK(state.execution.completedOperations == acquiredIntents_ + controlledRequests);
        CHECK(state.lifecycleState == LifecycleState::Running && state.lifecycleMode == LifecycleMode::None);
        f_.checkRecovered();
    }

    Fixture f_;
    uint32_t seed_;
    LifecycleMode mode_;
    std::array<Consumer, Workers> consumers_{};
    std::array<std::mt19937, Workers> rng_;
    std::array<std::vector<Intent>, Workers> intents_;
    Gate startService_;
    std::atomic<bool> stop_{false};
    std::atomic<uint32_t> nextId_{0};
    std::atomic<unsigned> activePermitUsers_{0};
    std::mutex mutex_;
    std::condition_variable changed_;
    unsigned revision_ = 0, producersReady_ = 0;
    bool workerFailed_ = false;
    std::map<uint32_t, Notice> notices_;
    std::map<EventScheduler::CorrelationId, Request> requests_;
    std::map<EventScheduler::CorrelationId, Response> terminal_;
    std::map<EventScheduler::CorrelationId, unsigned> requestCallbacks_;
    unsigned acceptedOperations_ = 0, rejectedOperations_ = 0;
    unsigned queueFull_ = 0, payloadFull_ = 0, lifecycleBlocked_ = 0;
    unsigned acceptedIntents_ = 0, acquiredIntents_ = 0, reentrantCallbacks_ = 0;
    uint32_t initialReplacements_ = 0, initialEvictions_ = 0;
};

void randomizedConcurrentOne() {
    StressRound(0x45531801u, LifecycleMode::Restart).run();
}

void randomizedConcurrentTwo() {
    StressRound(0x45531802u, LifecycleMode::FactoryReset).run();
}

void reservedGenerationCapacityR02() {
    constexpr auto maximum = std::numeric_limits<uint64_t>::max();
    using Access = EventSchedulerHostTestAccess;
    Fixture f;
    const auto consumer = f.addConsumer(0, 0);
    f.request(1, requestPolicy(2, QueuePriority::High), consumer);
    f.notification(3, {}, {consumer});
    f.freeze();
    f.checkRecovered();
    Access::initializeGeneration(f.scheduler, maximum - 8);
    CHECK(Access::generation(f.scheduler) == maximum - 8);

    const auto first = f.scheduler.request<TestPayload, TestPayload>(consumer, 1, TestPayload{41});
    CHECK(first.admission == Admission::Accepted && first.correlationId == 1);
    CHECK(Access::generation(f.scheduler) == maximum - 6);
    const auto second = f.scheduler.request<TestPayload, TestPayload>(consumer, 1, TestPayload{43});
    CHECK(second.admission == Admission::Accepted && second.correlationId == 2);
    CHECK(Access::generation(f.scheduler) == maximum - 4);
    CHECK(f.scheduler.diagnostics().reservedResponses == 2);
    const auto pending = fillIntents(f, consumer, 2, QueuePriority::High);
    CHECK(Access::generation(f.scheduler) == maximum - 2);

    const auto before = f.scheduler.diagnostics();
    CHECK(f.scheduler.publish<TestPayload>(3, TestPayload{1}) == Admission::GenerationExhausted);
    const auto rejected = f.scheduler.request<TestPayload, TestPayload>(consumer, 1, TestPayload{2});
    CHECK(rejected.admission == Admission::GenerationExhausted && rejected.correlationId == InvalidCorrelation);
    const auto noIntent = f.requestExecution(0, consumer, 2);
    CHECK(noIntent.admission == Admission::GenerationExhausted && !noIntent.token);
    const auto after = f.scheduler.diagnostics();
    CHECK(Access::generation(f.scheduler) == maximum - 2 && after.reservedResponses == 2);
    CHECK(after.queue.occupancy == before.queue.occupancy && after.queue.ordinaryReservations == 0);
    CHECK(after.payload.inUse == before.payload.inUse && after.stagedOrdinaryAdmissions == 0);

    std::vector<EventScheduler::CorrelationId> replies;
    f.listeners[0].request = [&](RequestContext& context) {
        const auto* payload = context.get<TestPayload>();
        CHECK(payload && context.topic() == 1);
        if (context.correlationId() == first.correlationId) {
            CHECK(Access::generation(f.scheduler) == maximum - 2 && payload->value == 41);
            CHECK(context.complete<TestPayload>(Completion::Success, TestPayload{42}));
        } else {
            CHECK(context.correlationId() == second.correlationId && payload->value == 43);
            CHECK(Access::generation(f.scheduler) == maximum - 1 && context.complete(Completion::Failed));
        }
    };
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.topic() == 2 && Access::generation(f.scheduler) == maximum);
        if (context.correlationId() == first.correlationId) {
            CHECK(context.status() == Completion::Success && context.get<TestPayload>() &&
                  context.get<TestPayload>()->value == 42);
        } else {
            CHECK(context.correlationId() == second.correlationId && context.status() == Completion::Failed &&
                  !context.get<TestPayload>());
        }
        replies.push_back(context.correlationId());
    };
    CHECK(f.dispatch(0, consumer) == 2 && replies.empty());
    CHECK(f.scheduler.diagnostics().readyResponses == 2 && Access::generation(f.scheduler) == maximum);
    cancelIntents(f, pending);
    CHECK(f.dispatch(0, consumer) == 2);
    CHECK((replies == std::vector<EventScheduler::CorrelationId>{first.correlationId, second.correlationId}));
    CHECK(Access::generation(f.scheduler) == maximum);
    f.checkRecovered();
}

void generationExhaustionRollbackR02() {
    struct TooLarge { unsigned char bytes[4000]; };
    constexpr auto maximum = std::numeric_limits<uint64_t>::max();
    using Access = EventSchedulerHostTestAccess;
    Fixture f;
    const auto consumer = f.addConsumer(0, 0);
    f.notification(1, {QueuePriority::Low, true}, {consumer});
    f.notification(2, {}, {consumer});
    f.request(3, requestPolicy(4, QueuePriority::High), consumer);
    f.freeze();
    f.checkRecovered();
    Access::initializeGeneration(f.scheduler, maximum - 9);

    CHECK(f.scheduler.publish<TrackedPayload>(1, f.lifetime, 11) == Admission::Accepted);
    CHECK(Access::generation(f.scheduler) == maximum - 8);
    const auto failed = f.scheduler.request<TestPayload, TooLarge>(consumer, 3, TestPayload{12});
    CHECK(failed.admission == Admission::PayloadCapacityExhausted && failed.correlationId == InvalidCorrelation);
    CHECK(Access::generation(f.scheduler) == maximum - 6);
    const auto rolledBack = f.scheduler.diagnostics();
    CHECK(rolledBack.freeResponses == 8 && rolledBack.queue.occupancy == 1 &&
          !rolledBack.queue.ordinaryReservations && !rolledBack.stagedOrdinaryAdmissions && rolledBack.payload.inUse == 1);

    const auto executing = f.requestExecution(0, consumer, 5, QueuePriority::High);
    CHECK(executing.admission == Admission::Accepted && Access::generation(f.scheduler) == maximum - 5);
    auto lease = f.acquire(0, executing.token);
    CHECK(lease && Access::generation(f.scheduler) == maximum - 5);
    const auto pending = f.requestExecution(0, consumer, 6, QueuePriority::Low);
    CHECK(pending.admission == Admission::Accepted && Access::generation(f.scheduler) == maximum - 4);
    const auto accepted = f.scheduler.request<TestPayload, TestPayload>(consumer, 3, TestPayload{19});
    CHECK(accepted.admission == Admission::Accepted && accepted.correlationId == 2 &&
          Access::generation(f.scheduler) == maximum - 2);
    CHECK(f.scheduler.publish<TrackedPayload>(1, f.lifetime, 21) == Admission::Accepted);
    CHECK(Access::generation(f.scheduler) == maximum - 1);
    CHECK(f.lifetime.constructed == 2 && f.lifetime.destroyed == 1);

    const auto before = f.scheduler.diagnostics();
    CHECK(f.scheduler.publish<TrackedPayload>(1, f.lifetime, 31) == Admission::GenerationExhausted);
    CHECK(f.lifetime.constructed == 3 && f.lifetime.destroyed == 2);
    CHECK(f.scheduler.publish<TrackedPayload>(2, f.lifetime, 32) == Admission::GenerationExhausted);
    CHECK(f.lifetime.constructed == 3);
    const auto rejected = f.scheduler.request<TestPayload, TestPayload>(consumer, 3, TestPayload{33});
    CHECK(rejected.admission == Admission::GenerationExhausted && rejected.correlationId == InvalidCorrelation);
    const auto rejectedIntent = f.requestExecution(0, consumer, 7);
    CHECK(rejectedIntent.admission == Admission::GenerationExhausted && !rejectedIntent.token);
    const auto after = f.scheduler.diagnostics();
    CHECK(Access::generation(f.scheduler) == maximum - 1 && after.queue.occupancy == before.queue.occupancy);
    CHECK(after.queue.replacements == 1 && !after.queue.ordinaryReservations && !after.stagedOrdinaryAdmissions);
    CHECK(after.reservedResponses == 1 && after.payload.inUse == before.payload.inUse && after.pendingExecutionIntents == 1);

    unsigned notifications = 0, responses = 0;
    f.listeners[0].request = [&](RequestContext& context) {
        CHECK(context.correlationId() == accepted.correlationId && context.get<TestPayload>() &&
              context.get<TestPayload>()->value == 19 && context.complete(Completion::Success));
    };
    f.listeners[0].response = [&](ResponseContext& context) {
        CHECK(context.correlationId() == accepted.correlationId && context.status() == Completion::Success &&
              !context.get<TestPayload>() && Access::generation(f.scheduler) == maximum);
        ++responses;
    };
    f.listeners[0].notification = [&](const NotificationContext& context) {
        CHECK(context.topic() == 1 && context.get<TrackedPayload>() && context.get<TrackedPayload>()->value == 21);
        ++notifications;
    };
    CHECK(f.dispatch(0, consumer) == 3 && notifications == 1 && responses == 1);
    CHECK(Access::generation(f.scheduler) == maximum && f.scheduler.diagnostics().execution.activeOperation == 5);
    cancelIntents(f, {pending.token});
    lease.reset();
    CHECK(f.scheduler.diagnostics().execution.completedOperations == 1 && f.lifetime.destroyed == 3);
    CHECK(f.scheduler.publish<TestPayload>(2, TestPayload{34}) == Admission::GenerationExhausted);
    CHECK(Access::generation(f.scheduler) == maximum);
    f.checkRecovered();
}
void pendingNotificationValidation() {
    Fixture f;
    const auto subscriber = f.addConsumer(0, 0);
    const auto unsubscribed = f.addConsumer(1, 1);
    f.notification(1, {}, {subscriber});
    CHECK(!f.scheduler.hasPendingNotification(subscriber, 1));
    f.freeze();
    CHECK(!f.scheduler.hasPendingNotification(subscriber, 1));

    CHECK(f.scheduler.publish<TestPayload>(1, TestPayload{1}) == Admission::Accepted);
    CHECK(!f.scheduler.hasPendingNotification(EventSchedulerTypes::InvalidConsumer, 1));
    CHECK(!f.scheduler.hasPendingNotification(subscriber, EventSchedulerTypes::InvalidTopic));
    CHECK(!f.scheduler.hasPendingNotification(subscriber, SchedulerEventDispatcher::TopicSlots));
    CHECK(!f.scheduler.hasPendingNotification(subscriber, 2));
    CHECK(!f.scheduler.hasPendingNotification(unsubscribed, 1));
    CHECK(f.dispatch(0, subscriber) == 1);
    f.checkRecovered();
}

void pendingNotificationPublication() {
    Fixture f;
    const auto subscriber = f.addConsumer(0, 0);
    f.notification(1, {}, {subscriber});
    f.notification(2, {}, {subscriber});
    f.freeze();

    CHECK(f.scheduler.publish<TestPayload>(1, TestPayload{1}) == Admission::Accepted);
    CHECK(f.scheduler.hasPendingNotification(subscriber, 1));
    CHECK(!f.scheduler.hasPendingNotification(subscriber, 2));
    CHECK(f.scheduler.publish<TestPayload>(1, TestPayload{2}) == Admission::Accepted);
    CHECK(f.scheduler.diagnostics().queue.occupancy == 2);
    CHECK(f.scheduler.hasPendingNotification(subscriber, 1));
    CHECK(f.dispatch(0, subscriber) == 2);
    CHECK(!f.scheduler.hasPendingNotification(subscriber, 1));
    f.checkRecovered();
}

void pendingNotificationPartialDelivery() {
    Fixture f;
    const auto first = f.addConsumer(0, 0);
    const auto second = f.addConsumer(1, 1);
    f.notification(1, {}, {first, second});
    f.freeze();

    CHECK(f.scheduler.publish<TestPayload>(1, TestPayload{1}) == Admission::Accepted);
    CHECK(f.scheduler.hasPendingNotification(first, 1));
    CHECK(f.scheduler.hasPendingNotification(second, 1));
    CHECK(f.dispatch(0, first) == 1);
    CHECK(!f.scheduler.hasPendingNotification(first, 1));
    CHECK(f.scheduler.hasPendingNotification(second, 1));
    CHECK(f.dispatch(1, second) == 1);
    CHECK(!f.scheduler.hasPendingNotification(first, 1));
    CHECK(!f.scheduler.hasPendingNotification(second, 1));
    f.checkRecovered();
}

void pendingNotificationHandover() {
    using Access = EventSchedulerHostTestAccess;
    Fixture f;
    const auto subscriber = f.addConsumer(0, 0);
    f.notification(1, {}, {subscriber});
    f.freeze();

    CHECK(f.scheduler.publish<TestPayload>(1, TestPayload{1}) == Admission::Accepted);
    Access::Handover handover;
    CHECK(Access::beginNotificationHandover(f.scheduler, &f.tasks[0], handover));
    CHECK(f.scheduler.hasPendingNotification(subscriber, 1));
    CHECK(Access::abortNotificationHandover(f.scheduler, handover));
    CHECK(f.scheduler.hasPendingNotification(subscriber, 1));
    CHECK(f.dispatch(0, subscriber) == 1);
    CHECK(!f.scheduler.hasPendingNotification(subscriber, 1));
    f.checkRecovered();
}

void pendingNotificationUncommittedAdmission() {
    Fixture f;
    const auto subscriber = f.addConsumer(0, 0);
    f.notification(1, {}, {subscriber});
    f.freeze();

    Gate constructing, resume;
    auto admission = runTask(f.tasks[1], [&] {
        return f.scheduler.publish<GatedPayload>(1, f.lifetime, 1, &constructing, &resume);
    });
    constructing.wait();
    const auto staged = f.scheduler.diagnostics();
    const bool pendingWhileReserved = f.scheduler.hasPendingNotification(subscriber, 1);
    resume.open();
    CHECK(await(admission) == Admission::Accepted);
    CHECK(staged.stagedOrdinaryAdmissions == 1 && staged.queue.ordinaryReservations == 1);
    CHECK(!pendingWhileReserved);
    CHECK(f.scheduler.hasPendingNotification(subscriber, 1));
    CHECK(f.dispatch(0, subscriber) == 1);
    CHECK(!f.scheduler.hasPendingNotification(subscriber, 1));
    f.checkRecovered();
}
} // namespace

int main() {
    const struct { const char* id; void (*run)(); } tests[] = {
        {"ES-INFRA-01", taskIdentity},
        {"ES-INFRA-02", notificationCounts},
        {"ES-INFRA-03", notificationBeforeWait},
        {"ES-INFRA-04", initialFixture},
        {"ES01.01", registration},
        {"ES02.01", noSubscribers}, {"ES02.02", notificationDelivery},
        {"ES03.01", notificationReplacement}, {"ES03.02", notificationEviction},
        {"ES03.03", starvationProtectedEviction},
        {"ES04.01", requestResponseDelivery},
        {"ES05.01", queueAdmissionFailure}, {"ES05.02", payloadAdmissionFailure},
        {"ES05.03", responseAdmissionFailure},
        {"ES06.01", terminalCompletion},
        {"ES07.01", unifiedArbitration}, {"ES07.02", blockedBypasses},
        {"ES08.01", executionIntents},
        {"ES09.01", executionSerialization},
        {"ES10.01", protectedQueueCapacity}, {"ES10.02", protectedResponseCapacity},
        {"ES11.01", wakeAdmissionAndDeduplication}, {"ES11.02", wakeWinnerAndResponse},
        {"ES11.03", wakePermitReleaseAndCancellation}, {"ES11.04", wakeDuringDrainAndBeforeWait},
        {"ES12.01", concurrentPublishers}, {"ES12.02", overlappingMulticastCallbacks},
        {"ES12.03", concurrentAdmissionAndResponse}, {"ES12.04", executionContention},
        {"ES12.05", reentrantAdmission}, {"ES12.06", concurrentAdmissionFailure},
        {"ES12.07", replacementRevalidation},
        {"ES13.01", restartDrain}, {"ES13.02", restartRejectsStagedNotification},
        {"ES13.03", restartRejectsStagedRequest},
        {"ES14.01", factoryCancelPending}, {"ES14.02", factoryAllowsActiveRequest},
        {"ES15.01", barrierActiveNotification}, {"ES15.02", barrierActiveResponse},
        {"ES15.03", barrierCancellationCleanup}, {"ES15.04-R05", barrierEvictionCleanupR05},
        {"ES16.01", abortDrainingAndResubmit}, {"ES16.02", abortCancellingWithCleanup},
        {"ES16.03", abortActiveProtectedCallback}, {"ES16.04", recoverAfterFailedPreparation},
        {"ES16.05", abortAfterPublishedResponse},
        {"ES17.01", queueAndPayloadAccounting}, {"ES17.02", responseAccounting},
        {"ES17.03", executionAccounting}, {"ES17.04", lifecycleAccounting},
        {"ES18.01", randomizedConcurrentOne}, {"ES18.02", randomizedConcurrentTwo},
        {"ES19.01-R02", reservedGenerationCapacityR02}, {"ES19.02-R02", generationExhaustionRollbackR02},
        {"ES20.01", pendingNotificationValidation}, {"ES20.02", pendingNotificationPublication},
        {"ES20.03", pendingNotificationPartialDelivery}, {"ES20.04", pendingNotificationHandover},
        {"ES20.05", pendingNotificationUncommittedAdmission}
    };
    unsigned smokeFailures = 0, functionalFailures = 0;
    for (const auto& test : tests) {
        try {
            test.run();
            std::cout << test.id << " PASS\n";
        } catch (const std::exception& error) {
            if (std::string(test.id).find("ES-INFRA-") == 0) {
                ++smokeFailures;
            } else {
                ++functionalFailures;
            }
            std::cout << test.id << " FAIL " << error.what() << '\n';
        }
    }
    std::cout << "ES-INFRA " << (smokeFailures ? "FAIL" : "PASS") << " failures=" << smokeFailures << '\n';
    std::cout << "ES01-ES20 " << (functionalFailures ? "FAIL" : "PASS")
              << " failures=" << functionalFailures << '\n';
    return smokeFailures || functionalFailures ? 1 : 0;
}
