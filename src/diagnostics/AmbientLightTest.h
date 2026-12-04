#pragma once

#include <limits>
#include <memory>
#include <new>
#include "../app/AppEvents.h"
#include "../events/EventDispatcher.h"
#include "../services/AmbientLightMonitor.h"

namespace AmbientLightTest
{
    inline bool monitor()
    {
        using Change = AmbientLightMonitor::Change;
        struct Provider
        {
            bool online = false;
            bool readyToRead = true;
            float lux = 0;
            unsigned attempts = 0;
            unsigned reads = 0;
            bool begin() { ++attempts; return online; }
            bool ready() const { return readyToRead; }
            float read() { ++reads; return lux; }
        } provider;
        AmbientLightConfig config;
        AmbientLightMonitor sensor;
        const auto tick = [&](uint64_t now) { return sensor.update(now, provider); };
        if (sensor.configure(config, 0) != Change::Enabled || tick(0) != Change::InitFailed ||
            tick(4999) != Change::None || sensor.measurement().available || provider.attempts != 1)
            return false;

        provider.online = true;
        if (tick(5000) != Change::Initialized || tick(5179) != Change::None ||
            sensor.measurement().available || tick(5180) != Change::Sample ||
            !sensor.measurement().valid || sensor.measurement().lux != 0 ||
            tick(5679) != Change::None || tick(5680) != Change::Sample ||
            sensor.measurement().monotonicMs != 5680 || provider.reads != 2)
            return false;

        provider.lux = std::numeric_limits<float>::quiet_NaN();
        if (tick(6180) != Change::Invalid || sensor.measurement().valid || !sensor.measurement().available)
            return false;
        provider.lux = -1;
        if (tick(6680) != Change::None)
            return false;
        provider.lux = 40;
        if (tick(7180) != Change::Sample || sensor.consecutiveFailures())
            return false;

        provider.lux = std::numeric_limits<float>::infinity();
        if (tick(7680) != Change::Invalid || tick(8180) != Change::None ||
            tick(8680) != Change::Unavailable || sensor.measurement().available ||
            tick(13679) != Change::None || tick(13680) != Change::Initialized || sensor.measurement().available)
            return false;
        provider.lux = 100;
        if (tick(13860) != Change::Sample)
            return false;
        provider.readyToRead = false;
        if (tick(16859) != Change::None || tick(16860) != Change::Stale ||
            !sensor.measurement().available || sensor.measurement().valid)
            return false;

        config.enabled = false;
        if (sensor.configure(config, 16861) != Change::Disabled ||
            sensor.measurement().available || sensor.measurement().valid ||
            tick(25000) != Change::None || provider.attempts != 3)
            return false;
        config.enabled = true;
        config.sampleIntervalMs = 1000;
        provider.readyToRead = true;
        constexpr auto start = std::numeric_limits<uint64_t>::max() - 99;
        if (sensor.configure(config, start) != Change::Enabled || tick(start) != Change::Initialized ||
            tick(79) != Change::None || tick(80) != Change::Sample)
            return false;

        config.sampleIntervalMs = 600;
        return sensor.configure(config, 81) == Change::None && tick(679) == Change::None &&
               tick(680) == Change::Sample && provider.attempts == 4;
    }

    inline bool events()
    {
        std::unique_ptr<EventQueue> queue(new (std::nothrow) EventQueue);
        if (!queue || !queue->begin())
            return false;
        std::unique_ptr<EventDispatcher> dispatcher(new (std::nothrow) EventDispatcher(*queue));
        if (!dispatcher)
            return false;
        if (queue->publish(AppEvents::createAmbientLightChanged({10, 0, true, true})) != PublishResult::Enqueued ||
            queue->publish(AppEvents::createAmbientLightChanged({20, 0, true, true})) != PublishResult::Replaced ||
            queue->size() != 1 || dispatcher->dispatchPending() != 1)
            return false;
        Event retained;
        AmbientLightMeasurement sample;
        if (!dispatcher->getRetainedEvent(AppEvents::AmbientLightChanged, retained) ||
            !retained.getPayload(sample) || sample.monotonicMs != 20 || !sample.valid || sample.lux != 0)
            return false;

        // A full queue rejects a new event type. After a slot is freed the
        // service can retry its pending state, replacing the retained sample.
        for (size_t i = 0; i < queue->capacity(); ++i)
            if (queue->publish(AppEvents::createModalDismissalRequested()) != PublishResult::Enqueued)
                return false;
        const auto disabled = AppEvents::createAmbientLightChanged({});
        if (queue->publish(disabled) != PublishResult::QueueFull ||
            !dispatcher->dispatchNext() || queue->publish(disabled) != PublishResult::Enqueued ||
            dispatcher->dispatchPending() != queue->capacity())
            return false;
        return dispatcher->getRetainedEvent(AppEvents::AmbientLightChanged, retained) &&
               retained.getPayload(sample) && !sample.available && !sample.valid;
    }
}
