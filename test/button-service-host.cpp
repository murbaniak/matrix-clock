#include <cassert>
#include <cstdio>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include "Arduino.h"
#include "BoardConfig.h"
#include "esp_timer.h"
#include "src/app/AppTopics.h"
#include "src/app/InputGestures.h"
#include "src/config/ConfigurationManager.h"
#include "src/config/CredentialStorage.h"
#include "src/core/FixedPoolBackend.h"
#include "src/core/FlashWriteCoordinator.h"
#include "src/events/DeliveryContexts.h"
#include "src/events/EventScheduler.h"
#include "src/services/ButtonService.h"

// Storage is unused by these tests. Construct the configuration objects with
// real references and substitute only the AUX generation read by ButtonService.
FlashWriteCoordinator::FlashWriteCoordinator()
    : _writerMutex(nullptr), _stateChanged(nullptr) {}

ConfigurationStorage::ConfigurationStorage(FlashWriteCoordinator& coordinator)
    : _flashWriteCoordinator(coordinator) {}

CredentialStorage::CredentialStorage(FlashWriteCoordinator& coordinator)
    : _flashWriteCoordinator(coordinator) {}

ConfigurationManager::ConfigurationManager(ConfigurationStorage& storage, CredentialStorage& credentials)
    : _configurationStorage(&storage), _credentialStorage(&credentials) {}

namespace {
uint32_t configuredAuxGeneration;
}

uint32_t ConfigurationManager::auxGeneration() const { return configuredAuxGeneration; }

// Hold a real scheduler claim so dispatch cannot take the second Pressed
// during one simulated display frame.
struct EventSchedulerHostTestAccess {
    using Handover = EventScheduler::CandidateHandover;

    static bool begin(EventScheduler& scheduler, TaskHandle_t task, Handover& handover) {
        const std::lock_guard<EventScheduler::MetadataMutex> lock(scheduler._metadataMutex);
        const auto consumers = scheduler.consumerMaskLocked();
        const auto winner = scheduler.selectCandidateLocked(consumers, true);
        return winner.queueId && winner.type == QueueEventType::Notification &&
               scheduler.beginHandoverLocked(task, winner, consumers, true, handover);
    }

    static bool abort(EventScheduler& scheduler, Handover& handover) {
        const std::lock_guard<EventScheduler::MetadataMutex> lock(scheduler._metadataMutex);
        SchedulerEventQueue::Delivery delivery;
        return scheduler.finishHandoverLocked(handover, false, delivery);
    }
};

namespace {
using namespace BoardConfig;
using Admission = EventSchedulerTypes::AdmissionResult;
constexpr auto ButtonTopic = AppTopics::ButtonStateChanged;
constexpr uint64_t GestureGeneration = 1;
constexpr uint32_t PairWindowMs = 350;
constexpr uint64_t pinMask(uint8_t pin) { return uint64_t{1} << pin; }

struct TaskScope {
    TaskHandle_t previous = HostFreeRTOS::currentTask;
    explicit TaskScope(TaskHandle_t task) { HostFreeRTOS::currentTask = task; }
    ~TaskScope() { HostFreeRTOS::currentTask = previous; }
};

struct Sample {
    uint64_t ms;
    uint64_t pressedPins = 0;
};

struct StopSampling {};

struct Sampler {
    tskTaskControlBlock task;
    void (*entry)(void*) = nullptr;
    void* context = nullptr;
    std::vector<Sample> samples;
    Sample current{0};
    size_t next = 0;
    uint64_t configuredPins = 0;
    std::vector<std::string> logs;
    std::function<void(uint64_t)> afterSample;
    std::function<void(uint64_t)> duringLog;
};

Sampler* sampler = nullptr;

struct Listener final : SchedulerEventListener {
    InputGestures gestures;
    std::vector<ButtonStateData> received;
    std::vector<ButtonAction> actions;

    Listener() { gestures.setDoublePressEnabled(ButtonId::Set, true); }

    void record(const InputGestures::Result& result) {
        for (uint8_t i = 0; i < result.count; ++i) {
            if (result.events[i].action != ButtonAction::Pressed)
                actions.push_back(result.events[i].action);
        }
    }

    void onNotification(const NotificationContext& context) override {
        assert(context.topic() == ButtonTopic);
        const auto* payload = context.get<ButtonStateData>();
        assert(payload);
        received.push_back(*payload);
        if (payload->id == ButtonId::Set)
            record(gestures.recognize(*payload, GestureGeneration, false));
    }
};

struct Fixture {
    FlashWriteCoordinator flash;
    ConfigurationStorage storage{flash};
    CredentialStorage credentials{flash};
    ConfigurationManager configuration{storage, credentials};
    FixedPoolBackend backend;
    PayloadManager payloads{backend};
    EventScheduler scheduler{payloads};
    ButtonService service{scheduler, configuration};
    tskTaskControlBlock displayTask;
    Listener listener;
    const EventScheduler::ConsumerId consumer = scheduler.registerConsumer(listener, &displayTask);
    const size_t initialLargestBlock = backend.statistics().largestAllocatableBlock;

    Fixture() {
        assert(consumer != EventSchedulerTypes::InvalidConsumer);
        assert(scheduler.registerNotificationPolicy(ButtonTopic, AppTopics::ButtonStateChangedPolicy));
        assert(scheduler.subscribeNotification(consumer, ButtonTopic));
        assert(scheduler.freezeRegistration());
    }

    size_t dispatch() {
        TaskScope current(&displayTask);
        return scheduler.dispatchPending(consumer);
    }

    // Models DisplayEngine's capture, scheduler dispatch and cutoff check.
    // No legacy events are staged in this fixture.
    void displayFrame(const std::function<bool(uint32_t&)>& capture) {
        uint32_t cutoff = 0;
        const bool valid = capture(cutoff);
        dispatch();
        if (valid && !scheduler.hasPendingNotification(consumer, ButtonTopic))
            listener.record(listener.gestures.expire(ButtonId::Set, cutoff, GestureGeneration));
    }

    void frameAt(uint32_t cutoff, bool valid = true) {
        displayFrame([=](uint32_t& captured) {
            captured = cutoff;
            return valid;
        });
    }

    void publish(ButtonAction action, uint32_t sampleMs, uint32_t pressId) {
        assert(scheduler.publish<ButtonStateData>(ButtonTopic,
            ButtonStateData{ButtonId::Set, action, sampleMs, pressId, 0}) == Admission::Accepted);
    }

    void publishShortPress(uint32_t pressed, uint32_t released, uint32_t pressId) {
        publish(ButtonAction::Pressed, pressed, pressId);
        publish(ButtonAction::ShortPress, released, pressId);
    }

    void checkRecovered() const {
        const auto state = scheduler.diagnostics();
        assert(!state.queue.occupancy && !state.queue.ordinaryReservations && !state.queue.lifecycleReservations);
        assert(state.freeResponses == ResponseRecord::Capacity && !state.reservedResponses &&
               !state.readyResponses && !state.deliveringResponses);
        assert(!state.pendingExecutionIntents && !state.stagedOrdinaryAdmissions &&
               !state.activeOrdinaryDeliveries && !state.activeLifecycleDeliveries && !state.cancellationCleanups);
        assert(!state.payload.inUse && !state.payload.lifecycleInUse &&
               !state.payload.inlineStorage.inUse && !state.payload.backendStorage.inUse);
        const auto stats = backend.statistics();
        assert(!stats.allocatedBytes && stats.largestAllocatableBlock == initialLargestBlock);
    }
};

// Occupy the ordinary backend blocks while preserving the lifecycle reserve.
struct OccupiedPool {
    FixedPoolBackend& backend;
    struct Block { void* address; size_t size; };
    std::vector<Block> blocks;

    explicit OccupiedPool(FixedPoolBackend& backend) : backend(backend) {}
    ~OccupiedPool() { release(); }

    void exhaust() {
        for (const size_t size : {MATRIX_FIXED_POOL_LARGE_SIZE, MATRIX_FIXED_POOL_MEDIUM_SIZE,
                                  MATRIX_FIXED_POOL_SMALL_SIZE}) {
            while (auto* address = backend.allocate(size, 1, PayloadCapacity::Ordinary))
                blocks.push_back({address, size});
        }
        assert(!blocks.empty());
    }

    void release() {
        for (const auto& block : blocks)
            backend.deallocate(block.address, block.size, 1, PayloadCapacity::Ordinary);
        blocks.clear();
    }
};

void runSampler(Fixture& f, Sampler& script) {
    sampler = &script;
    assert(f.service.begin());
    assert(script.configuredPins == (pinMask(BUTTON_SELECT) | pinMask(BUTTON_PLUS) |
        pinMask(BUTTON_MINUS) | pinMask(BUTTON_SET) | pinMask(BUTTON_AUX)));
    assert(script.entry);
    TaskScope current(&script.task);
    try {
        script.entry(script.context);
        assert(false && "ButtonService task returned unexpectedly");
    } catch (const StopSampling&) {
        assert(script.next == script.samples.size());
    }
    sampler = nullptr;
}

void checkSample(const ButtonStateData& sample, ButtonId id, ButtonAction action,
                 uint32_t ms, uint32_t pressId, uint32_t generation) {
    assert(sample.id == id && sample.action == action && sample.sampleTimeMs == ms &&
           sample.pressId == pressId && sample.auxGeneration == generation);
}

void typedPublication() {
    Fixture f;
    Sampler script;
    configuredAuxGeneration = 73;
    script.samples = {{10, pinMask(BUTTON_AUX)}, {40, pinMask(BUTTON_AUX)}, {50}, {80}};
    script.afterSample = [&](uint64_t ms) {
        if (ms == 40)
            configuredAuxGeneration = 91;
    };
    runSampler(f, script);
    assert(f.dispatch() == 2 && f.listener.received.size() == 2);
    checkSample(f.listener.received[0], ButtonId::Aux, ButtonAction::Pressed, 40, 1, 73);
    checkSample(f.listener.received[1], ButtonId::Aux, ButtonAction::ShortPress, 80, 1, 73);
    f.checkRecovered();
}

void failedPressedAdmission() {
    Fixture f;
    OccupiedPool pool(f.backend);
    pool.exhaust();
    Sampler script;
    const auto plus = pinMask(BUTTON_PLUS);
    script.samples = {{10, plus}, {40, plus}, {540, plus}, {700, plus}, {710}, {740},
                      {750, plus}, {780, plus}, {790}, {820},
                      {830, plus}, {860, plus}, {870}, {900}};
    script.afterSample = [&](uint64_t ms) {
        if (ms == 40) {
            assert(script.logs.size() == 1 && script.logs.back() == "[BUTTON] PLUS Pressed (dropped)\r\n");
            assert(f.dispatch() == 0);
            pool.release();
        }
        if (ms == 740) {
            assert(script.logs.size() == 1 && f.dispatch() == 0);
            pool.exhaust();
        }
        if (ms == 780) {
            assert(script.logs.size() == 2 && script.logs.back() == "[BUTTON] PLUS Pressed (dropped)\r\n");
            assert(f.dispatch() == 0);
            pool.release();
        }
        if (ms == 820)
            assert(script.logs.size() == 2 && f.dispatch() == 0);
    };
    runSampler(f, script);
    assert(f.dispatch() == 2 && f.listener.received.size() == 2);
    checkSample(f.listener.received[0], ButtonId::Plus, ButtonAction::Pressed, 860, 3, 0);
    checkSample(f.listener.received[1], ButtonId::Plus, ButtonAction::ShortPress, 900, 3, 0);
    f.checkRecovered();
}

void publicationWatermark() {
    Fixture f;
    uint32_t cutoff = 123;
    assert(!f.service.publicationWatermark(cutoff) && cutoff == 123);
    OccupiedPool pool(f.backend);
    Sampler script;
    const auto firstButtons = pinMask(BUTTON_SET) | pinMask(BUTTON_SELECT);
    script.samples = {{10, firstButtons}, {40, firstButtons},
                      {50, firstButtons | pinMask(BUTTON_AUX)}, {80, firstButtons | pinMask(BUTTON_AUX)}};
    script.duringLog = [&](uint64_t ms) {
        assert(ms == 40 || ms == 80);
        assert(f.service.publicationWatermark(cutoff));
        assert(cutoff == (ms == 40 ? 9u : 49u));
    };
    script.afterSample = [&](uint64_t ms) {
        assert(f.service.publicationWatermark(cutoff) && cutoff == ms - 1);
        if (ms == 40) {
            assert(script.logs.size() == 2 && f.dispatch() == 2);
            pool.exhaust();
        }
    };
    runSampler(f, script);
    assert(script.logs.size() == 3 && script.logs.back() == "[BUTTON] AUX Pressed (dropped)\r\n");
    assert(f.dispatch() == 0);
    pool.release();
    f.checkRecovered();
}

void singlePressExpiration() {
    Fixture f;
    f.publishShortPress(40, 80, 1);
    f.frameAt(80);
    f.frameAt(80 + PairWindowMs);
    assert(f.listener.actions.empty());
    f.frameAt(80 + PairWindowMs + 1);
    f.frameAt(1000);
    assert((f.listener.actions == std::vector<ButtonAction>{ButtonAction::ShortPress}));
    f.checkRecovered();
}

void delayedDoublePressDelivery() {
    Fixture f;
    f.publishShortPress(40, 80, 1);
    f.publishShortPress(200, 240, 2);
    f.frameAt(1000);
    assert(f.listener.received.size() == 4);
    assert((f.listener.actions == std::vector<ButtonAction>{ButtonAction::DoublePress}));
    f.checkRecovered();
}

void pendingNotificationProtection() {
    Fixture f;
    f.publishShortPress(40, 80, 1);
    f.frameAt(80);
    assert(f.listener.received.size() == 2 && f.listener.actions.empty());

    f.publish(ButtonAction::Pressed, 200, 2);
    EventSchedulerHostTestAccess::Handover handover;
    assert(EventSchedulerHostTestAccess::begin(f.scheduler, &f.displayTask, handover));
    f.frameAt(1000);
    assert(f.listener.received.size() == 2 && f.listener.actions.empty());

    assert(EventSchedulerHostTestAccess::abort(f.scheduler, handover));
    f.publish(ButtonAction::ShortPress, 240, 2);
    f.frameAt(1000);
    assert(f.listener.received.size() == 4);
    assert((f.listener.actions == std::vector<ButtonAction>{ButtonAction::DoublePress}));
    f.checkRecovered();
}

void invalidWatermark() {
    Fixture f;
    f.publishShortPress(40, 80, 1);
    f.frameAt(1000, false);
    assert(f.listener.received.size() == 2 && f.listener.actions.empty());
    f.frameAt(1000);
    f.frameAt(1100);
    assert((f.listener.actions == std::vector<ButtonAction>{ButtonAction::ShortPress}));
    f.checkRecovered();
}

void timestampRollover() {
    constexpr uint32_t released = std::numeric_limits<uint32_t>::max() - 20;
    {
        Fixture f;
        f.publishShortPress(released - 40, released, 1);
        f.frameAt(released + PairWindowMs);
        assert(f.listener.actions.empty());
        f.frameAt(released + PairWindowMs + 1);
        f.frameAt(1000);
        assert((f.listener.actions == std::vector<ButtonAction>{ButtonAction::ShortPress}));
        f.checkRecovered();
    }
    {
        Fixture f;
        f.publishShortPress(released - 40, released, 1);
        f.publishShortPress(30, 70, 2);
        f.frameAt(1000);
        assert(f.listener.received.size() == 4);
        assert((f.listener.actions == std::vector<ButtonAction>{ButtonAction::DoublePress}));
        f.checkRecovered();
    }
}
}

void pinMode(uint8_t pin, int mode) {
    assert(sampler && mode == INPUT_PULLUP);
    sampler->configuredPins |= pinMask(pin);
}

int digitalRead(uint8_t pin) {
    assert(sampler && (sampler->configuredPins & pinMask(pin)));
    return sampler->current.pressedPins & pinMask(pin) ? LOW : HIGH;
}

int64_t esp_timer_get_time() { return static_cast<int64_t>(sampler->current.ms * 1000); }

int xTaskCreatePinnedToCore(void (*entry)(void*), const char*, unsigned, void* context,
                            unsigned, TaskHandle_t* handle, int) {
    assert(sampler && !sampler->entry);
    sampler->entry = entry;
    sampler->context = context;
    *handle = &sampler->task;
    return pdPASS;
}

void vTaskDelayUntil(TickType_t* wake, TickType_t interval) {
    assert(interval == 10);
    *wake += interval;
    if (sampler->next && sampler->afterSample)
        sampler->afterSample(sampler->current.ms);
    if (sampler->next == sampler->samples.size())
        throw StopSampling{};
    sampler->current = sampler->samples[sampler->next++];
}

void captureButtonSerial(const uint8_t* data, size_t length) {
    sampler->logs.emplace_back(reinterpret_cast<const char*>(data), length);
    if (sampler->duringLog)
        sampler->duringLog(sampler->current.ms);
}

int main() {
    const struct { const char* id; void (*run)(); } tests[] = {
        {"BS01", typedPublication}, {"BS02", failedPressedAdmission}, {"BS03", publicationWatermark},
        {"BS04", singlePressExpiration}, {"BS05", delayedDoublePressDelivery},
        {"BS06", pendingNotificationProtection}, {"BS07", invalidWatermark}, {"BS08", timestampRollover},
    };
    for (const auto& test : tests) {
        std::printf("%s\n", test.id);
        std::fflush(stdout);
        test.run();
        std::printf("%s PASS\n", test.id);
    }
}
