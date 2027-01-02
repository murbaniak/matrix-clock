#include <cassert>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <malloc.h>
#include <mutex>
#include <new>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>

#include "src/app/AppTopics.h"
#include "src/core/FixedPoolBackend.h"
#include "src/events/EventScheduler.h"
#include "src/services/TelemetryService.h"

namespace {
thread_local size_t* allocationCounter = nullptr;

struct CountAllocations {
    size_t* previous = allocationCounter;
    explicit CountAllocations(size_t& count) { allocationCounter = &count; }
    ~CountAllocations() { allocationCounter = previous; }
};

void countAllocation() {
    if (allocationCounter)
        ++*allocationCounter;
}
}

void* operator new(size_t size) {
    countAllocation();
    if (auto* storage = std::malloc(size ? size : 1))
        return storage;
    throw std::bad_alloc{};
}

void* operator new(size_t size, std::align_val_t alignment) {
    countAllocation();
    if (auto* storage = _aligned_malloc(size ? size : 1, static_cast<size_t>(alignment)))
        return storage;
    throw std::bad_alloc{};
}

void* operator new[](size_t size) { return ::operator new(size); }
void* operator new[](size_t size, std::align_val_t alignment) { return ::operator new(size, alignment); }
void operator delete(void* storage) noexcept { std::free(storage); }
void operator delete(void* storage, std::align_val_t) noexcept { _aligned_free(storage); }
void operator delete[](void* storage) noexcept { ::operator delete(storage); }
void operator delete[](void* storage, std::align_val_t alignment) noexcept { ::operator delete(storage, alignment); }
void operator delete(void* storage, size_t) noexcept { ::operator delete(storage); }
void operator delete[](void* storage, size_t) noexcept { ::operator delete[](storage); }
void operator delete(void* storage, size_t, std::align_val_t alignment) noexcept { ::operator delete(storage, alignment); }
void operator delete[](void* storage, size_t, std::align_val_t alignment) noexcept { ::operator delete[](storage, alignment); }

void captureSerial(const char*) {}

namespace {
using namespace AppTopics;

using ServiceReader = const TelemetryService&;
static_assert(std::is_same_v<decltype(std::declval<ServiceReader>().weather()), WeatherData>);
static_assert(std::is_same_v<decltype(std::declval<ServiceReader>().ambientLight()), AmbientLightData>);
static_assert(std::is_same_v<decltype(std::declval<ServiceReader>().presence()), PresenceData>);
static_assert(std::is_same_v<decltype(std::declval<ServiceReader>().indoorTemperature()), IndoorTemperatureData>);
static_assert(std::is_same_v<decltype(std::declval<ServiceReader>().snapshot()), TelemetrySnapshot>);

auto fields(const WeatherData& sample) {
    return std::tie(sample.observedUtc, sample.receivedMs, sample.temperatureCelsius,
                    sample.apparentCelsius, sample.humidityPercent, sample.pressureHpa,
                    sample.trend, sample.windKmh, sample.condition, sample.status,
                    sample.isDay, sample.configurationEpoch, sample.freshnessMs);
}

auto fields(const AmbientLightData& sample) {
    return std::tie(sample.monotonicMs, sample.lux, sample.valid, sample.available, sample.stale);
}

auto fields(const PresenceData& sample) {
    return std::tie(sample.monotonicMs, sample.moving, sample.stationary, sample.valid,
                    sample.available, sample.transitionGeneration, sample.absenceStartedMs);
}

auto fields(const IndoorTemperatureData& sample) {
    return std::tie(sample.monotonicMs, sample.celsius, sample.valid, sample.available, sample.stale);
}

WeatherData weatherSample(unsigned generation, uint64_t receivedMs) {
    const float value = static_cast<float>(generation);
    const bool odd = generation % 2 != 0;
    return {1700000000 + static_cast<int64_t>(generation), receivedMs,
            value + 0.25f, value + 0.5f, 40.0f + value / 8, 1000.0f + value,
            odd ? PressureTrend::Rising : PressureTrend::Falling, value / 2,
            odd ? WeatherCondition::Rain : WeatherCondition::Clear,
            odd ? WeatherStatus::Valid : WeatherStatus::Stale, odd,
            generation + 1, 2000 + generation};
}

void assertOtherMeasurements(const TelemetrySnapshot& actual, const TelemetrySnapshot& expected) {
    assert(fields(actual.ambientLight) == fields(expected.ambientLight));
    assert(fields(actual.presence) == fields(expected.presence));
    assert(fields(actual.indoorTemperature) == fields(expected.indoorTemperature));
}

void assertSnapshot(const TelemetrySnapshot& actual, const TelemetrySnapshot& expected) {
    assert(fields(actual.weather) == fields(expected.weather));
    assertOtherMeasurements(actual, expected);
}

struct TaskScope {
    TaskHandle_t previous = HostFreeRTOS::currentTask;
    explicit TaskScope(TaskHandle_t task) { HostFreeRTOS::currentTask = task; }
    ~TaskScope() { HostFreeRTOS::currentTask = previous; }
};

struct Listener final : SchedulerEventListener {
    size_t allocationCalls = 0;
    size_t deliveries = 0;
    TelemetryService service;

    void onNotification(const NotificationContext& context) override {
        ++deliveries;
        const CountAllocations measure(allocationCalls);
        service.onNotification(context);
    }
};

struct Fixture {
    FixedPoolBackend backend;
    PayloadManager payloads{backend};
    tskTaskControlBlock task;
    Listener listener;
    EventScheduler scheduler{payloads};
    const EventScheduler::ConsumerId consumer = scheduler.registerConsumer(listener, &task);
    const size_t initialLargestBlock = backend.statistics().largestAllocatableBlock;
    size_t schedulerAllocationCalls = 0;

    Fixture() {
        assert(consumer != EventSchedulerTypes::InvalidConsumer);
        subscribe(WeatherChanged, WeatherChangedPolicy);
        subscribe(AmbientLightChanged, AmbientLightChangedPolicy);
        subscribe(PresenceChanged, PresenceChangedPolicy);
        subscribe(IndoorTemperatureChanged, IndoorTemperatureChangedPolicy);
        subscribe(DateTimeChanged, DateTimeChangedPolicy);
        assert(scheduler.freezeRegistration());
    }

    void subscribe(TopicId topic, const NotificationPolicy& policy) {
        assert(scheduler.registerNotificationPolicy(topic, policy));
        assert(scheduler.subscribeNotification(consumer, topic));
    }

    template<class T>
    void deliver(TopicId topic, const T& sample) {
        const TaskScope current(&task);
        const auto previousDeliveries = listener.deliveries;
        {
            const CountAllocations measure(schedulerAllocationCalls);
            assert(scheduler.publish<T>(topic, sample) == EventScheduler::AdmissionResult::Accepted);
            assert(payloads.diagnostics().inUse == 1);
            assert(scheduler.dispatchPending(consumer) == 1);
        }
        assert(listener.deliveries == previousDeliveries + 1);
        const auto usage = payloads.diagnostics();
        assert(usage.inUse == 0 && usage.inlineStorage.inUse == 0 && usage.backendStorage.inUse == 0);
        const auto storage = backend.statistics();
        assert(storage.allocatedBytes == 0 && storage.largestAllocatableBlock == initialLargestBlock);
    }
};

// Both threads start each round together and finish before the next sample.
class Rendezvous {
public:
    void wait() {
        std::unique_lock<std::mutex> lock(mutex);
        const auto round = generation;
        if (++arrived == 2) {
            arrived = 0;
            ++generation;
            ready.notify_all();
        } else {
            ready.wait(lock, [&] { return generation != round; });
        }
    }

private:
    std::mutex mutex;
    std::condition_variable ready;
    unsigned generation = 0;
    unsigned arrived = 0;
};

void checkConcurrentReads(Fixture& fixture, const TelemetrySnapshot& baseline, size_t& getterAllocations) {
    constexpr unsigned rounds = 256;
    const unsigned first = baseline.weather.configurationEpoch;
    Rendezvous rendezvous;
    const auto& service = fixture.listener.service;
    std::thread reader([&] {
        for (unsigned round = 1; round <= rounds; ++round) {
            const auto previous = round == 1 ? baseline.weather : weatherSample(first + round - 1, round - 1);
            const auto next = weatherSample(first + round, round);
            rendezvous.wait();
            for (unsigned attempt = 0; attempt < 8; ++attempt) {
                const CountAllocations measure(getterAllocations);
                const auto snapshot = service.snapshot();
                assert(fields(snapshot.weather) == fields(previous) || fields(snapshot.weather) == fields(next));
                assertOtherMeasurements(snapshot, baseline);
                const auto weather = service.weather();
                assert(fields(weather) == fields(previous) || fields(weather) == fields(next));
            }
            rendezvous.wait();
            const CountAllocations measure(getterAllocations);
            assert(fields(service.snapshot().weather) == fields(next));
        }
    });
    for (unsigned round = 1; round <= rounds; ++round) {
        rendezvous.wait();
        fixture.deliver(WeatherChanged, weatherSample(first + round, round));
        rendezvous.wait();
    }
    reader.join();
}
}

int main() {
    Fixture fixture;
    const auto& service = fixture.listener.service;
    size_t getterAllocations = 0;

    // TS-01: default availability through both read interfaces.
    {
        const CountAllocations measure(getterAllocations);
        const auto initial = service.snapshot();
        assert(initial.weather.status == WeatherStatus::Unavailable);
        assert(!initial.ambientLight.available && !initial.ambientLight.valid);
        assert(!initial.presence.available && !initial.presence.valid);
        assert(!initial.indoorTemperature.available && !initial.indoorTemperature.valid);
        assert(service.weather().status == WeatherStatus::Unavailable);
        const auto ambient = service.ambientLight();
        const auto presence = service.presence();
        const auto indoor = service.indoorTemperature();
        assert(!ambient.available && !ambient.valid);
        assert(!presence.available && !presence.valid);
        assert(!indoor.available && !indoor.valid);
    }
    std::puts("TS-01 PASS");

    // TS-02 through TS-05: type routing, all fields, and independent copies.
    TelemetrySnapshot expected{
        weatherSample(7, 100),
        AmbientLightData{101, 123.75f, false, true, true},
        PresenceData{102, false, false, true, true, 17, 89},
        IndoorTemperatureData{103, -4.25f, false, true, true},
    };
    fixture.deliver(WeatherChanged, expected.weather);
    fixture.deliver(AmbientLightChanged, expected.ambientLight);
    fixture.deliver(PresenceChanged, expected.presence);
    fixture.deliver(IndoorTemperatureChanged, expected.indoorTemperature);
    assertSnapshot(service.snapshot(), expected);
    fixture.deliver(WeatherChanged, expected.ambientLight);
    assertSnapshot(service.snapshot(), expected);
    fixture.deliver(AmbientLightChanged, expected.indoorTemperature);
    assertSnapshot(service.snapshot(), expected);
    fixture.deliver(PresenceChanged, expected.weather);
    assertSnapshot(service.snapshot(), expected);
    fixture.deliver(IndoorTemperatureChanged, expected.presence);
    assertSnapshot(service.snapshot(), expected);
    fixture.deliver(DateTimeChanged, weatherSample(22, 160));
    {
        const CountAllocations measure(getterAllocations);
        assertSnapshot(service.snapshot(), expected);
        auto weather = service.weather();
        auto ambient = service.ambientLight();
        auto presence = service.presence();
        auto indoor = service.indoorTemperature();
        assert(fields(weather) == fields(expected.weather));
        assert(fields(ambient) == fields(expected.ambientLight));
        assert(fields(presence) == fields(expected.presence));
        assert(fields(indoor) == fields(expected.indoorTemperature));
        weather.receivedMs = 0;
        ambient.lux = 0;
        presence.transitionGeneration = 0;
        indoor.celsius = 0;
        auto snapshot = service.snapshot();
        snapshot.weather = weather;
        snapshot.ambientLight = ambient;
        snapshot.presence = presence;
        snapshot.indoorTemperature = indoor;
        assert(fields(snapshot.weather) != fields(expected.weather));
        assert(fields(snapshot.ambientLight) != fields(expected.ambientLight));
        assert(fields(snapshot.presence) != fields(expected.presence));
        assert(fields(snapshot.indoorTemperature) != fields(expected.indoorTemperature));
        assertSnapshot(service.snapshot(), expected);
    }
    std::puts("TS-02 through TS-05 PASS");

    // TS-07/TS-08: check every update after reclamation, including rollover
    // and late samples. Keep an earlier copy across repeated payload reuse.
    const auto retained = service.snapshot();
    const auto original = expected;
    fixture.deliver(AmbientLightChanged, AmbientLightData{});
    assert(fields(service.ambientLight()) == fields(AmbientLightData{}));
    fixture.deliver(IndoorTemperatureChanged, IndoorTemperatureData{});
    assert(fields(service.indoorTemperature()) == fields(IndoorTemperatureData{}));
    const uint64_t timestamps[] = {
        std::numeric_limits<uint64_t>::max(), 0, uint64_t{1} << 32, 37, 12,
    };
    expected.ambientLight.valid = true;
    expected.ambientLight.stale = false;
    expected.presence.moving = true;
    expected.presence.stationary = true;
    expected.presence.absenceStartedMs = 0;
    expected.indoorTemperature.valid = true;
    expected.indoorTemperature.stale = false;
    ++expected.weather.configurationEpoch;
    for (const auto timestamp : timestamps) {
        auto weather = expected.weather;
        weather.receivedMs = timestamp;
        if (timestamp != 37 && timestamp != 12)
            expected.weather = weather;
        auto ambient = expected.ambientLight;
        ambient.monotonicMs = timestamp;
        if (timestamp == 37 || timestamp == 12)
        {
            ambient.valid = false;
            ambient.stale = true;
        }
        else
        {
            expected.ambientLight = ambient;
        }
        expected.presence.monotonicMs = timestamp;
        auto indoor = expected.indoorTemperature;
        indoor.monotonicMs = timestamp;
        if (timestamp == 37 || timestamp == 12)
        {
            indoor.valid = false;
            indoor.stale = true;
        }
        else
        {
            expected.indoorTemperature = indoor;
        }
        fixture.deliver(WeatherChanged, weather);
        fixture.deliver(AmbientLightChanged, ambient);
        fixture.deliver(PresenceChanged, expected.presence);
        fixture.deliver(IndoorTemperatureChanged, indoor);
        assertSnapshot(service.snapshot(), expected);
        assertSnapshot(retained, original);
    }

    auto staleAmbient = expected.ambientLight;
    staleAmbient.valid = false;
    staleAmbient.stale = true;
    fixture.deliver(AmbientLightChanged, staleAmbient);
    staleAmbient.available = false;
    fixture.deliver(AmbientLightChanged, staleAmbient);
    fixture.deliver(AmbientLightChanged, expected.ambientLight);
    expected.ambientLight = staleAmbient;
    assertSnapshot(service.snapshot(), expected);

    const PresenceData absent{5000, false, false, true, true, 18, 4900};
    fixture.deliver(PresenceChanged, absent);
    assert(fields(service.presence()) == fields(absent));

    auto stalePresence = absent;
    stalePresence.valid = false;
    --stalePresence.monotonicMs;
    fixture.deliver(PresenceChanged, stalePresence);
    assert(fields(service.presence()) == fields(absent));

    stalePresence.monotonicMs = absent.monotonicMs;
    fixture.deliver(PresenceChanged, stalePresence);
    assert(fields(service.presence()) == fields(stalePresence));
    auto duplicateStale = stalePresence;
    ++duplicateStale.transitionGeneration;
    fixture.deliver(PresenceChanged, duplicateStale);
    assert(fields(service.presence()) == fields(stalePresence));

    auto unavailablePresence = stalePresence;
    unavailablePresence.available = false;
    fixture.deliver(PresenceChanged, unavailablePresence);
    assert(fields(service.presence()) == fields(unavailablePresence));

    PresenceData reset;
    reset.transitionGeneration = absent.transitionGeneration;
    fixture.deliver(PresenceChanged, reset);
    assert(fields(service.presence()) == fields(reset));

    expected.presence = PresenceData{5001, false, false, true, true, 19, 5001};
    fixture.deliver(PresenceChanged, expected.presence);
    assertSnapshot(service.snapshot(), expected);

    const auto indoor = expected.indoorTemperature;
    auto invalidIndoor = indoor;
    invalidIndoor.valid = false;
    fixture.deliver(IndoorTemperatureChanged, invalidIndoor);
    assert(fields(service.indoorTemperature()) == fields(invalidIndoor));
    fixture.deliver(IndoorTemperatureChanged, indoor);
    assert(fields(service.indoorTemperature()) == fields(invalidIndoor));

    auto staleIndoor = invalidIndoor;
    staleIndoor.stale = true;
    fixture.deliver(IndoorTemperatureChanged, staleIndoor);
    assert(fields(service.indoorTemperature()) == fields(staleIndoor));
    auto duplicateIndoor = staleIndoor;
    duplicateIndoor.celsius += 1;
    fixture.deliver(IndoorTemperatureChanged, duplicateIndoor);
    assert(fields(service.indoorTemperature()) == fields(staleIndoor));

    auto unavailableIndoor = staleIndoor;
    unavailableIndoor.available = false;
    fixture.deliver(IndoorTemperatureChanged, unavailableIndoor);
    assert(fields(service.indoorTemperature()) == fields(unavailableIndoor));

    expected.indoorTemperature = {indoor.monotonicMs + 1, 24.75f, true, true};
    fixture.deliver(IndoorTemperatureChanged, expected.indoorTemperature);
    assertSnapshot(service.snapshot(), expected);

    fixture.deliver(IndoorTemperatureChanged, IndoorTemperatureData{});
    assert(fields(service.indoorTemperature()) == fields(IndoorTemperatureData{}));
    expected.indoorTemperature = {120, 25.25f, true, true};
    fixture.deliver(IndoorTemperatureChanged, expected.indoorTemperature);
    assertSnapshot(service.snapshot(), expected);

    checkConcurrentReads(fixture, expected, getterAllocations);
    std::puts("TS-06 through TS-08 PASS");

    auto weather = weatherSample(1000, 500);
    weather.status = WeatherStatus::Valid;
    weather.freshnessMs = 100;
    auto weatherEpoch = weather.configurationEpoch;
    fixture.listener.service.configureWeather(true, weatherEpoch);
    assert(service.weather(500).status == WeatherStatus::Unavailable);
    fixture.deliver(WeatherChanged, weather);
    assert(fields(service.weather(499)) == fields(weather));
    assert(fields(service.weather(599)) == fields(weather));
    auto expired = weather;
    expired.status = WeatherStatus::Stale;
    assert(fields(service.weather(600)) == fields(expired));
    assert(fields(service.weather()) == fields(weather));

    auto delayed = expired;
    --delayed.receivedMs;
    fixture.deliver(WeatherChanged, delayed);
    delayed.receivedMs = weather.receivedMs + 1;
    --delayed.observedUtc;
    fixture.deliver(WeatherChanged, delayed);
    assert(fields(service.weather()) == fields(weather));
    fixture.deliver(WeatherChanged, expired);
    assert(fields(service.weather()) == fields(expired));
    expired.freshnessMs = 120;
    fixture.deliver(WeatherChanged, expired);
    assert(fields(service.weather()) == fields(expired));
    weather.freshnessMs = 200;
    fixture.deliver(WeatherChanged, weather);
    assert(fields(service.weather(600)) == fields(weather));

    fixture.listener.service.configureWeather(true, ++weatherEpoch);
    assert(service.weather(600).status == WeatherStatus::Unavailable);
    WeatherData unavailable;
    unavailable.configurationEpoch = weatherEpoch;
    fixture.deliver(WeatherChanged, unavailable);
    fixture.deliver(WeatherChanged, weather);
    assert(service.weather().status == WeatherStatus::Unavailable);
    assert(service.weather().configurationEpoch == weatherEpoch);
    weather.configurationEpoch = weatherEpoch;
    --weather.observedUtc;
    fixture.deliver(WeatherChanged, weather);
    assert(fields(service.weather(600)) == fields(weather));

    fixture.listener.service.configureWeather(false, ++weatherEpoch);
    assert(service.weather(600).status == WeatherStatus::Unavailable);
    unavailable.configurationEpoch = weatherEpoch;
    fixture.deliver(WeatherChanged, unavailable);
    fixture.listener.service.configureWeather(true, ++weatherEpoch);
    assert(service.weather(600).status == WeatherStatus::Unavailable);
    weather.configurationEpoch = weatherEpoch;
    fixture.deliver(WeatherChanged, weather);
    assert(fields(service.weather(600)) == fields(weather));

    ++weather.configurationEpoch;
    fixture.deliver(WeatherChanged, weather);
    assert(service.weather(600).status == WeatherStatus::Unavailable);
    fixture.listener.service.configureWeather(true, weather.configurationEpoch);
    assert(fields(service.weather(600)) == fields(weather));
    std::puts("Weather admission, expiration, invalidation and recovery PASS");

    // TS-09: callback and getter C++ allocations are tracked separately
    // from scheduler C++ allocations and fixed-pool payload reservations.
    const auto payloadUsage = fixture.payloads.diagnostics();
    assert(payloadUsage.backendStorage.allocations == fixture.listener.deliveries);
    assert(fixture.listener.allocationCalls == 0 && getterAllocations == 0);
    std::printf("TS-09 PASS (callback new calls %zu, getter new calls %zu)\n",
                fixture.listener.allocationCalls, getterAllocations);
    std::printf("Scheduler new calls %zu, fixed-pool payload reservations %u\n",
                fixture.schedulerAllocationCalls, static_cast<unsigned>(payloadUsage.backendStorage.allocations));
    std::printf("sizeof(TelemetrySnapshot) = %zu, sizeof(TelemetryService) = %zu\n",
                sizeof(TelemetrySnapshot), sizeof(TelemetryService));
}
