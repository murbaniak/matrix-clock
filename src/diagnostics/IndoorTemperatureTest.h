#pragma once

#include <memory>
#include "../app/AppEvents.h"
#include "../events/EventDispatcher.h"
#include "../services/IndoorTemperatureMonitor.h"
#include "../services/Max6675Protocol.h"

namespace IndoorTemperatureTest
{
    static_assert(Max6675Protocol::decode(0) == 0);
    static_assert(Max6675Protocol::decode(9) == 0.25f);
    static_assert(Max6675Protocol::decode(0x7FF8) == 1023.75f);
    static_assert(Max6675Protocol::decode(4) < 0);
    static_assert(Max6675Protocol::decode(2) < 0);
    static_assert(Max6675Protocol::decode(0x8000) < 0);
    static_assert(Max6675Protocol::simulatedTemperature(0, false) == 0);
    static_assert(Max6675Protocol::simulatedTemperature(2048, false) == 25);
    static_assert(Max6675Protocol::simulatedTemperature(4095, false) == 50);
    static_assert(Max6675Protocol::simulatedTemperature(4095, true) < 0);

    inline bool monitor()
    {
        using Change = IndoorTemperatureMonitor::Change;
        struct Provider
        {
            unsigned starts = 0;
            float reading = 0;
            void begin() { ++starts; }
            float read() { return reading; }
        } provider;
        IndoorTemperatureMonitor monitor;
        TemperatureSensorConfig config;
        constexpr uint64_t start = UINT64_MAX - 100;
        const auto tick = [&](uint64_t elapsed) { return monitor.update(config, start + elapsed, provider); };
        if (tick(0) != Change::Started || tick(249) != Change::None ||
            tick(250) != Change::Sample || monitor.measurement().celsius != 0 ||
            !monitor.measurement().valid || tick(2250) != Change::Sample ||
            monitor.measurement().monotonicMs != start + 2250)
            return false;
        provider.reading = -1;
        if (tick(4250) != Change::Invalid || monitor.measurement().valid || !monitor.measurement().available ||
            tick(6250) != Change::None || tick(8250) != Change::Unavailable ||
            monitor.measurement().available || tick(13249) != Change::None ||
            tick(13250) != Change::Started || provider.starts != 2)
            return false;
        provider.reading = 22.25f;
        if (tick(13500) != Change::Sample || monitor.measurement().celsius != 22.25f ||
            tick(23500) != Change::Stale || monitor.measurement().valid)
            return false;
        config.enabled = false;
        if (tick(23501) != Change::Disabled || tick(30000) != Change::None ||
            monitor.measurement().available || provider.starts != 2)
            return false;
        config.enabled = true;
        return tick(30001) == Change::Started && tick(30250) == Change::None &&
               tick(30251) == Change::Sample && monitor.measurement().valid;
    }

    inline bool events()
    {
        auto queue = std::unique_ptr<EventQueue>(new (std::nothrow) EventQueue);
        if (!queue || !queue->begin())
            return false;
        auto dispatcher = std::unique_ptr<EventDispatcher>(new (std::nothrow) EventDispatcher(*queue));
        if (!dispatcher ||
            queue->publish(AppEvents::createIndoorTemperatureChanged({1, 0, true, true})) != PublishResult::Enqueued ||
            queue->publish(AppEvents::createIndoorTemperatureChanged({2, 22.25f, true, true})) != PublishResult::Replaced ||
            dispatcher->dispatchPending() != 1)
            return false;
        Event retained;
        IndoorTemperatureMeasurement sample;
        return dispatcher->getRetainedEvent(AppEvents::IndoorTemperatureChanged, retained) &&
               retained.getPayload(sample) && sample.valid && sample.monotonicMs == 2 && sample.celsius == 22.25f;
    }
}
