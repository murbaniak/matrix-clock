#pragma once

#include <memory>
#include <new>
#include "../app/AppEvents.h"
#include "../events/EventDispatcher.h"
#include "../services/Ld2410Parser.h"
#include "../services/PresenceMonitor.h"

namespace PresenceSensorTest
{
    inline bool parser()
    {
        Ld2410Parser parser;
        uint8_t report[] = {0xF4, 0xF3, 0xF2, 0xF1, 13, 0, 2, 0xAA, 0,
                            0x51, 0, 0, 0, 0, 0x3B, 0, 0, 0x55, 0, 0xF8, 0xF7, 0xF6, 0xF5};
        uint8_t found = 0;
        auto feed = [&](const uint8_t* data, size_t bytes)
        {
            unsigned count = 0;
            for (size_t i = 0; i < bytes; ++i)
                count += parser.feed(data[i], found);
            return count;
        };
        for (uint8_t targets = 0; targets <= 3; ++targets)
        {
            report[8] = targets;
            if (feed(report, sizeof(report)) != 1 || found != targets)
                return false;
        }

        report[8] = 4;
        if (feed(report, sizeof(report)))
            return false;
        report[8] = 2;
        report[22] = 0;
        if (feed(report, sizeof(report)))
            return false;
        report[22] = 0xF5;
        if (feed(report, 12) || feed(report, sizeof(report)) != 1 || found != 2)
            return false;
        report[4] = 255;
        if (feed(report, sizeof(report)))
            return false;
        const uint8_t engineering[] = {
            0xF4,0xF3,0xF2,0xF1,35,0,1,0xAA,3,0x1E,0,0x3C,0,0,0x39,0,0,
            8,8,0x3C,0x22,5,3,3,4,3,6,5,0,0,0x39,0x10,0x13,6,6,8,4,0x60,1,0x55,0,
            0xF8,0xF7,0xF6,0xF5
        };
        return feed(engineering, sizeof(engineering)) == 1 && found == 3;
    }

    inline bool monitor()
    {
        PresenceConfig config;
        config.staleTimeoutMs = 200;
        PresenceMonitor monitor;
        constexpr uint64_t start = UINT64_MAX - 99;
        if (!monitor.configure(config, start) || !monitor.readyToStart(start))
            return false;
        monitor.started(start);
        if (!monitor.observe(0, start) || !monitor.measurement().valid || monitor.measurement().present() ||
            !monitor.observe(1, 20) || !monitor.measurement().moving || monitor.measurement().stationary ||
            !monitor.observe(2, 30) || monitor.measurement().moving || !monitor.measurement().stationary ||
            !monitor.observe(2, 40) || monitor.measurement().monotonicMs != 40 || monitor.observe(4, 50))
            return false;
        config.dimBrightnessPercent = 12;
        if (monitor.configure(config, 60) || !monitor.running() ||
            monitor.tick(239) || !monitor.tick(240) || monitor.measurement().valid ||
            !monitor.measurement().available)
            return false;
        if (monitor.tick(540) || monitor.tick(1040) || !monitor.tick(1540) ||
            monitor.measurement().available || monitor.running() ||
            monitor.readyToStart(6539) || !monitor.readyToStart(6540))
            return false;
        monitor.started(6540);
        if (!monitor.observe(3, 6540) || !monitor.measurement().available ||
            !monitor.measurement().moving || !monitor.measurement().stationary)
            return false;
        config.enabled = false;
        if (!monitor.configure(config, 6541) || monitor.readyToStart(12000) ||
            monitor.measurement().valid || monitor.measurement().available || monitor.observe(1, 12000))
            return false;
        config.enabled = true;
        return monitor.configure(config, 12000) && monitor.readyToStart(12000);
    }

    inline bool events()
    {
        auto queue = std::unique_ptr<EventQueue>(new (std::nothrow) EventQueue);
        if (!queue || !queue->begin())
            return false;
        auto dispatcher = std::unique_ptr<EventDispatcher>(new (std::nothrow) EventDispatcher(*queue));
        if (!dispatcher ||
            queue->publish(AppEvents::createPresenceChanged({10, true, false, true, true})) != PublishResult::Enqueued ||
            queue->publish(AppEvents::createPresenceChanged({20, false, false, true, true})) != PublishResult::Replaced ||
            dispatcher->dispatchPending() != 1)
            return false;
        Event retained;
        PresenceMeasurement sample;
        return dispatcher->getRetainedEvent(AppEvents::PresenceChanged, retained) && retained.getPayload(sample) &&
               sample.valid && sample.available && !sample.present() && sample.monotonicMs == 20;
    }
}
