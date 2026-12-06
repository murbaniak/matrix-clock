#pragma once

#include <algorithm>
#include <memory>
#include "../app/AppEvents.h"
#include "../display/AutomaticBrightness.h"
#include "../display/MeasurementFreshness.h"
#include "../display/PresenceController.h"
#include "../graphics/Font5x7.h"
#include "../views/IndoorTemperatureView.h"
#include "../views/OutdoorTemperatureView.h"
#include "../views/TemperatureText.h"

namespace MeasurementFreshnessTest
{
    inline uint64_t now;
    inline uint64_t clock() { return now; }

    inline bool run()
    {
        using namespace AppEvents;
        constexpr uint64_t start = UINT64_MAX - 30;
        now = start;
        auto queue = std::unique_ptr<EventQueue>(new (std::nothrow) EventQueue);
        if (!queue || !queue->begin())
            return false;
        auto dispatcher = std::unique_ptr<EventDispatcher>(new (std::nothrow) EventDispatcher(*queue));
        if (!dispatcher)
            return false;
        MeasurementFreshness freshness(clock);
        MeasurementFreshness::Policy policy{{true, 50}, {true, 65}, {true, 70}};
        freshness.configure(policy);
        dispatcher->setRetainedTransform(MeasurementFreshness::transform, &freshness);

        struct Listener : EventListener
        {
            explicit Listener(EventDispatcher& dispatcher) : dispatcher(dispatcher) {}
            EventDispatcher& dispatcher;
            IndoorTemperatureMeasurement indoor;
            AmbientLightMeasurement ambient;
            PresenceMeasurement presence;
            WeatherData weather;
            AutomaticBrightness brightness;
            PresenceController controller;
            unsigned count = 0;
            bool recursive = false;
            void onEvent(const Event& event) override
            {
                ++count;
                recursive |= dispatcher.dispatchNext();
                dispatcher.refreshRetainedEvents();
                switch (event.id())
                {
                    case IndoorTemperatureChanged: event.getPayload(indoor); break;
                    case AmbientLightChanged:
                        if (event.getPayload(ambient))
                            brightness.observe(ambient, now);
                        break;
                    case PresenceChanged:
                        if (event.getPayload(presence))
                            controller.observe(presence, now);
                        break;
                    case WeatherChanged: event.getPayload(weather); break;
                }
            }
        } listener(*dispatcher), late(*dispatcher);

        listener.brightness.configure(BrightnessConfig{}, policy.ambient.timeoutMs);
        PresenceConfig presencePolicy;
        presencePolicy.inactivityTimeoutMs = 15;
        presencePolicy.staleTimeoutMs = policy.presence.timeoutMs;
        listener.controller.configure(presencePolicy);
        IndoorTemperatureView indoor;
        OutdoorTemperatureView outdoor;
        TemperatureViewConfig viewConfig;
        viewConfig.showIcon = false;
        viewConfig.appearance.foregroundColor = MatrixColors::Green;
        indoor.configure(viewConfig, TemperatureUnit::Fahrenheit);
        outdoor.configure(viewConfig, TemperatureUnit::Fahrenheit);
        if (!dispatcher->subscribe(IndoorTemperatureChanged, indoor) ||
            !dispatcher->subscribe(WeatherChanged, outdoor))
            return false;
        for (const auto id : {IndoorTemperatureChanged, AmbientLightChanged, PresenceChanged, WeatherChanged})
            if (!dispatcher->subscribe(id, listener))
                return false;

        const auto publish = [&](const Event& event)
        {
            return queue->publish(event) == PublishResult::Enqueued;
        };
        const auto frame = [&](uint64_t elapsed)
        {
            now = start + elapsed;
            dispatcher->dispatchPending();
            dispatcher->refreshRetainedEvents();
            listener.brightness.update(now);
            listener.controller.update(now);
        };
        FrameBuffer actualBuffer, expectedBuffer;
        Graphics actual(actualBuffer), expected(expectedBuffer);
        Font5x7 font;
        actual.setFont(font);
        expected.setFont(font);
        const auto renders = [&](TemperatureView& view, const char* text)
        {
            actual.clear();
            expected.clear();
            view.renderFrame(actual, now);
            expected.drawText((FrameBuffer::Width - expected.measureText(text)) / 2, 1,
                              text, MatrixColors::Green);
            return std::equal(actualBuffer.data(), actualBuffer.data() + FrameBuffer::PixelCount,
                              expectedBuffer.data());
        };

        WeatherData weather;
        weather.receivedMs = start;
        weather.freshnessMs = 35;
        weather.temperatureCelsius = 20;
        weather.status = WeatherStatus::Valid;
        if (!publish(createIndoorTemperatureChanged({start, 0, true, true})) ||
            !publish(createAmbientLightChanged({start, 250, true, true})) ||
            !publish(createPresenceChanged({start, false, false, true, true, 1, start})) ||
            !publish(createWeatherChanged(weather)))
            return false;
        frame(0);
        if (listener.count != 4 || !listener.indoor.valid || !listener.ambient.valid ||
            !listener.presence.valid || listener.weather.status != WeatherStatus::Valid ||
            !renders(indoor, "32\xC2\xB0") || !renders(outdoor, "68\xC2\xB0"))
            return false;
        frame(34);
        if (listener.controller.outputState() != PresenceController::State::Dimmed ||
            listener.brightness.state() != AutomaticBrightness::State::Tracking)
            return false;
        // Renew an identical reading at its old deadline; process pending input first.
        if (!publish(createIndoorTemperatureChanged({start + 50, 0, true, true})))
            return false;
        frame(50);
        if (listener.count != 6 || !listener.indoor.valid || listener.indoor.monotonicMs != start + 50 ||
            listener.weather.status != WeatherStatus::Stale || !renders(outdoor, "--\xC2\xB0"))
            return false;
        // An already expired old sample cannot displace the newer valid snapshot.
        if (!publish(createIndoorTemperatureChanged({start, 0, true, true})))
            return false;
        frame(70);
        if (listener.count != 8 || !listener.indoor.valid || listener.ambient.valid || !listener.ambient.available ||
            listener.presence.valid || !listener.presence.available ||
            listener.controller.outputState() != PresenceController::State::Active ||
            listener.brightness.state() != AutomaticBrightness::State::Fallback)
            return false;

        // Subscribe after the deadline, before the next expiry scan.
        now = start + 100;
        if (!dispatcher->subscribe(IndoorTemperatureChanged, late) || late.count != 1 ||
            late.indoor.valid || !late.indoor.stale || !late.indoor.available ||
            listener.count != 9 || !renders(indoor, "--\xC2\xB0"))
            return false;
        Event retained;
        IndoorTemperatureMeasurement reading;
        if (!dispatcher->getRetainedEvent(IndoorTemperatureChanged, retained) || !retained.getPayload(reading) ||
            reading.valid || !reading.stale)
            return false;
        char text[16];
        formatIndoorTemperature(reading, true, policy.indoor.timeoutMs, now, TemperatureUnit::Celsius,
                                text, sizeof(text));
        if (std::strcmp(text, "STALE") || !publish(createIndoorTemperatureChanged({start + 50, 0, false, true, true})))
            return false;
        frame(101);
        if (listener.count != 9 || late.count != 1 || listener.recursive || late.recursive)
            return false;

        weather.receivedMs = start + 102;
        weather.freshnessMs = 10;
        if (!publish(createWeatherChanged(weather)) ||
            !publish(createIndoorTemperatureChanged({start + 102, 0, true, true})) ||
            !publish(createAmbientLightChanged({start + 102, 250, true, true})) ||
            !publish(createPresenceChanged({start + 102, false, false, true, true, 2, start + 102})))
            return false;
        frame(102);
        if (!renders(indoor, "32\xC2\xB0") || !renders(outdoor, "68\xC2\xB0") ||
            listener.brightness.state() != AutomaticBrightness::State::Tracking ||
            listener.controller.outputState() != PresenceController::State::Active)
            return false;
        policy.indoor.timeoutMs = 5;
        freshness.configure(policy);
        frame(107);
        if (!listener.indoor.stale || listener.weather.status != WeatherStatus::Valid)
            return false;
        frame(112);
        if (listener.weather.status != WeatherStatus::Stale)
            return false;

        // Expired at initial delivery, then ordinary invalid and unavailable reports.
        if (!publish(createIndoorTemperatureChanged({start + 110, 5, true, true})))
            return false;
        frame(116);
        if (!listener.indoor.stale || listener.indoor.valid)
            return false;
        if (!publish(createIndoorTemperatureChanged({start + 116, 5, false, true})))
            return false;
        frame(116);
        if (listener.indoor.valid || listener.indoor.stale || !listener.indoor.available)
            return false;
        if (!publish(createIndoorTemperatureChanged({})))
            return false;
        frame(117);
        if (listener.indoor.available || listener.indoor.stale)
            return false;
        policy.ambient.enabled = false;
        freshness.configure(policy);
        frame(118);
        return !listener.ambient.available && !listener.ambient.valid &&
               listener.brightness.state() == AutomaticBrightness::State::Fallback;
    }
}
