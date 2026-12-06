#pragma once

#include <memory>
#include <new>
#include "../app/AppEvents.h"
#include "../app/InputGestures.h"
#include "../display/PresenceController.h"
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

    inline bool coalescedTransitions(PresenceInactiveMode mode)
    {
        class Listener final : public EventListener
        {
        public:
            void onEvent(const Event& event) override
            {
                PresenceMeasurement sample;
                if (event.getPayload(sample))
                    controller.observe(sample, now);
            }
            PresenceController controller;
            uint64_t now = 0;
        };
        auto queue = std::unique_ptr<EventQueue>(new (std::nothrow) EventQueue);
        if (!queue || !queue->begin())
            return false;
        auto dispatcher = std::unique_ptr<EventDispatcher>(new (std::nothrow) EventDispatcher(*queue));
        Listener display;
        Listener late;
        PresenceConfig config;
        config.inactivityTimeoutMs = 100;
        config.staleTimeoutMs = 300;
        config.inactiveMode = mode;
        display.controller.configure(config);
        late.controller.configure(config);
        using State = PresenceController::State;
        const auto inactive = mode == PresenceInactiveMode::Off ? State::Off : State::Dimmed;
        constexpr uint64_t start = UINT64_MAX - 200;
        PresenceMonitor monitor(UINT32_MAX - 1);
        monitor.configure(config, start);
        monitor.started(start);

        const auto publish = [&](uint8_t targets, uint64_t elapsed, PublishResult result)
        {
            return monitor.observe(targets, start + elapsed) &&
                   queue->publish(AppEvents::createPresenceChanged(monitor.measurement())) == result;
        };
        const auto dispatch = [&](uint64_t elapsed)
        {
            display.now = start + elapsed;
            return dispatcher->dispatchPending() == 1;
        };
        const auto state = [&](uint64_t elapsed)
        {
            display.controller.update(start + elapsed);
            return display.controller.outputState();
        };
        if (!dispatcher || !dispatcher->subscribe(AppEvents::PresenceChanged, display) ||
            !publish(0, 0, PublishResult::Enqueued) || !dispatch(0) || state(100) != inactive ||
            !publish(1, 110, PublishResult::Enqueued) || monitor.measurement().transitionGeneration != 0 ||
            !publish(0, 120, PublishResult::Replaced) || !dispatch(120) ||
            state(120) != State::Active || state(219) != State::Active || state(220) != inactive)
            return false;

        late.now = start + 220;
        if (!dispatcher->subscribe(AppEvents::PresenceChanged, late))
            return false;
        late.controller.update(late.now);
        if (late.controller.outputState() != inactive)
            return false;

        // Several transitions collapse into a snapshot for just the final absence.
        if (!publish(1, 225, PublishResult::Enqueued) || !publish(0, 226, PublishResult::Replaced) ||
            !publish(1, 227, PublishResult::Replaced) || !publish(0, 228, PublishResult::Replaced) ||
            !publish(0, 229, PublishResult::Replaced) || monitor.measurement().absenceStartedMs != start + 228 ||
            !dispatch(230) || state(230) != State::Active)
            return false;

        InputGestures gestures;
        const bool wakeOnly = display.controller.noteActivity(start + 231);
        if (wakeOnly || !gestures.accepts({ButtonId::Select, ButtonAction::Pressed}, 0, false, wakeOnly) ||
            !gestures.accepts({ButtonId::Select, ButtonAction::ShortPress}, 0, false) ||
            state(330) != State::Active || state(331) != inactive)
            return false;

        // Renew locally after the sensor starts an interval but before it is dispatched.
        if (!publish(1, 340, PublishResult::Enqueued) || !publish(0, 341, PublishResult::Replaced))
            return false;
        display.controller.noteActivity(start + 350);
        if (!dispatch(351) || state(449) != State::Active || state(450) != inactive ||
            !publish(1, 460, PublishResult::Enqueued) || !publish(0, 461, PublishResult::Replaced))
            return false;
        display.controller.setInteractionOverride(true, start + 462);
        display.controller.setInteractionOverride(false, start + 470);
        return dispatch(471) && state(569) == State::Active && state(570) == inactive;
    }

    inline bool observationEpochs()
    {
        PresenceConfig config;
        config.staleTimeoutMs = 1000;
        config.failureThreshold = 2;
        PresenceMonitor monitor;
        monitor.configure(config, 0);
        monitor.started(0);
        if (!monitor.observe(0, 0))
            return false;
        const auto first = monitor.measurement().transitionGeneration;
        if (!monitor.tick(500) || monitor.measurement().valid || !monitor.measurement().available ||
            !monitor.observe(0, 600) || monitor.measurement().transitionGeneration != first ||
            monitor.measurement().absenceStartedMs != 0 ||
            !monitor.observe(0, 1600) || monitor.measurement().transitionGeneration == first ||
            monitor.measurement().absenceStartedMs != 1600)
            return false;
        const auto afterGap = monitor.measurement().transitionGeneration;
        if (!monitor.tick(2100) || !monitor.tick(2600) || monitor.measurement().available ||
            monitor.readyToStart(7599) || !monitor.readyToStart(7600))
            return false;
        monitor.started(7600);
        if (!monitor.observe(0, 7600) || monitor.measurement().transitionGeneration == afterGap ||
            monitor.measurement().absenceStartedMs != 7600)
            return false;
        const auto beforeDisable = monitor.measurement().transitionGeneration;
        config.enabled = false;
        if (!monitor.configure(config, 7601) || monitor.measurement().valid || monitor.measurement().available)
            return false;
        config.enabled = true;
        if (!monitor.configure(config, 7700))
            return false;
        monitor.started(7700);
        return monitor.observe(0, 7700) && monitor.measurement().transitionGeneration != beforeDisable &&
               monitor.measurement().absenceStartedMs == 7700;
    }
}
