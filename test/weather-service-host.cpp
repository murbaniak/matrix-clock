#include <cassert>
#include <cstdio>
#include <cstring>
#include <ctime>
#include "src/services/WeatherService.h"
#include "src/services/DateTimeService.h"
#include "src/services/LocationResolver.h"
#include "src/config/ConfigurationManager.h"
#include "src/app/AppEvents.h"
#include "src/display/MeasurementFreshness.cpp"
#include "src/display/AutomaticBrightness.cpp"
#include "src/display/BrightnessController.cpp"
#include "src/diagnostics/AutomaticBrightnessTest.h"
#include "src/diagnostics/AmbientLightTest.h"
#include "src/diagnostics/IndoorTemperatureTest.h"
#include "src/diagnostics/PresenceControllerTest.h"

namespace
{
    uint64_t now = 1000;
    constexpr time_t Utc = 1796946600;
    time_t mockTime(time_t*) { return Utc + now / 1000; }
}

#define time mockTime
#include "src/services/WeatherService.cpp"
#undef time

namespace
{
    void (*entry)(void*) = nullptr;
    void* task = nullptr;
    uint32_t revision = 1, epoch = 1;
    unsigned calls = 0, resolutions = 0, tick = 0;
    WeatherConfig desired;
    LocationResolutionRequest location;
    WeatherData published;
    WeatherService* service = nullptr;
    struct Done {};

    void changeLocation(const char* postal)
    {
        std::strcpy(location.location.postalCode, postal);
        location.location.resolved = false;
        ++location.generation;
        ++epoch;
        ++revision;
    }

    struct Provider : IWeatherProvider
    {
        FetchResult fetchCurrent(const LocationConfig& resolved, uint32_t timeoutMs, WeatherData& data) override
        {
            assert(std::strcmp(resolved.postalCode, "8134") == 0);
            ++calls;
            assert(timeoutMs == (calls < 3 ? 10000 : 12000));
            if (calls == 2)
                return {FetchStatus::Retry};
            if (calls == 3)
            {
                desired.enabled = false;
                ++revision;
                ++epoch;
            }
            data.observedUtc = mockTime(nullptr) - 20;
            data.temperatureCelsius = 0;
            return {FetchStatus::Success};
        }
    };
}

void captureSerial(const char*) {}
int64_t esp_timer_get_time() { return now * 1000; }
DateTimeService::DateTimeService(EventQueue& events, const ConfigurationManager& config)
    : _eventQueue(events), _configuration(config) {}
DateTimeMode DateTimeService::getMode() const { return DateTimeMode::Ntp; }
bool DateTimeService::hasSynchronized() const { return true; }

bool ConfigurationManager::copyWeatherConfig(WeatherConfig& config, LocationResolutionRequest& request,
                                              uint32_t& enabledEpoch, uint32_t& prior) const
{
    if (prior == revision) return false;
    prior = revision;
    enabledEpoch = epoch;
    config = desired;
    request = location;
    return true;
}

PublishResult EventQueue::publish(const Event& event)
{
    assert(event.id() == AppEvents::WeatherChanged && event.getPayload(published));
    return PublishResult::Enqueued;
}

int xTaskCreatePinnedToCore(void(*run)(void*), const char*, unsigned, void* arg, unsigned, void**, int)
{
    entry = run;
    task = arg;
    return pdPASS;
}

FetchResult LocationResolver::resolve(const LocationConfig& query, uint32_t, LocationConfig& result)
{
    if (++resolutions == 1)
    {
        assert(std::strcmp(query.postalCode, "8001") == 0);
        changeLocation("8134");
    }
    result = query;
    result.resolved = true;
    return {FetchStatus::Success};
}

void vTaskDelay(TickType_t)
{
    switch (tick++)
    {
        case 0:
            assert(!calls && !resolutions && published.status == WeatherStatus::Unavailable);
            changeLocation("8001");
            desired.enabled = true;
            ++epoch;
            ++revision;
            break;
        case 1:
            assert(!calls && !resolutions);
            WiFi.connected = WL_CONNECTED;
            break;
        case 2:
        {
            WeatherService::Resolution resolved;
            assert(resolutions == 2 && !calls && !service->takeResolution(resolved));
            break;
        }
        case 3:
        {
            WeatherService::Resolution resolved;
            assert(service->takeResolution(resolved) && resolved.generation == location.generation);
            assert(std::strcmp(resolved.location.postalCode, "8134") == 0);
            assert(calls == 1 && published.status == WeatherStatus::Valid && published.temperatureCelsius == 0);
            auto event = AppEvents::createWeatherChanged(published);
            MeasurementFreshness::Policy policy;
            policy.weatherEpoch = epoch + 1;
            assert(MeasurementFreshness::transformAt(event, nullptr, policy, now) ==
                   EventDispatcher::RetainedUpdate::Changed);
            desired.updateIntervalMs = 400000;
            desired.staleTimeoutMs = 25000;
            ++revision;
            now = 11000;
            break;
        }
        case 4:
            assert(calls == 1 && published.status == WeatherStatus::Stale);
            now = 301000;
            break;
        case 5:
            assert(calls == 1 && published.status == WeatherStatus::Stale);
            desired.staleTimeoutMs = 600000;
            desired.updateIntervalMs = 300000;
            ++revision;
            now = 301000;
            break;
        case 6:
            assert(calls == 2 && published.status == WeatherStatus::Valid);
            desired.retryIntervalMs = 120000;
            desired.requestTimeoutMs = 12000;
            ++revision;
            now += 60000;
            break;
        case 7:
            assert(calls == 2);
            desired.retryIntervalMs = 30000;
            ++revision;
            break;
        case 8:
            assert(calls == 3 && published.status == WeatherStatus::Unavailable);
            desired.enabled = true;
            ++epoch;
            ++revision;
            location.location.resolved = true;
            break;
        case 9:
            assert(calls == 4 && published.status == WeatherStatus::Valid);
            ++revision; // Unrelated revision leaves the schedule alone.
            break;
        case 10:
            assert(calls == 4);
            throw Done{};
    }
}

int main()
{
    assert(AmbientLightTest::monitor() && IndoorTemperatureTest::monitor());
    assert(AutomaticBrightnessTest::run());
    assert(PresenceControllerTest::policy() && PresenceControllerTest::interactionTiming());
    PresenceController presence;
    PresenceConfig policy;
    policy.inactivityTimeoutMs = 5000;
    policy.staleTimeoutMs = 10000;
    presence.configure(policy);
    presence.observe({1000, false, false, true, true, 1, 1000}, 1000);
    presence.update(4000);
    assert(presence.state() == PresenceController::State::Active);
    policy.inactivityTimeoutMs = 2000;
    policy.dimBrightnessPercent = 25;
    presence.configure(policy);
    presence.update(4000);
    assert(presence.state() == PresenceController::State::Dimmed &&
           presence.restrictBrightness(100, presence.state()) == 25);
    policy.inactiveMode = PresenceInactiveMode::Off;
    presence.configure(policy);
    presence.update(4000);
    assert(presence.state() == PresenceController::State::Off);
    policy.enabled = false;
    presence.configure(policy);
    presence.update(4000);
    assert(presence.state() == PresenceController::State::Active);
    desired.enabled = false;
    desired.updateIntervalMs = 300000;
    EventQueue queue;
    ConfigurationManager configuration;
    DateTimeService clock(queue, configuration);
    Provider provider;
    WeatherService weather(queue, clock, provider, configuration);
    service = &weather;
    assert(weather.begin());
    try { entry(task); } catch (const Done&) {}
    assert(tick == 11);
    std::puts("PASS live weather, request scheduling, freshness, obsolete requests and location");
}
