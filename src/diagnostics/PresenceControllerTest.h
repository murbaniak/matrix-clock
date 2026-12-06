#pragma once

#include "../display/PresenceController.h"
#include "../config/ConfigurationDefaults.h"
#include "../config/ViewDurationConfig.h"
#include "../graphics/HorizontalScroller.h"
#include "../graphics/MatrixColor.h"
#include "../app/InputGestures.h"
#include "../services/ButtonState.h"

namespace PresenceControllerTest
{
    inline bool gestures()
    {
        InputGestures gestures;
        for (const auto id : {ButtonId::Select, ButtonId::Plus, ButtonId::Minus, ButtonId::Set, ButtonId::Aux})
        {
            if (gestures.tracks(id) || gestures.accepts({id, ButtonAction::LongPress}, 0, false) ||
                gestures.accepts({id, ButtonAction::Pressed}, 0, false, true) ||
                !gestures.tracks(id) || gestures.accepts({id, ButtonAction::Repeat}, 0, false) ||
                gestures.accepts({id, ButtonAction::LongPress}, 1, false) ||
                gestures.accepts({id, ButtonAction::ShortPress}, 1, false) ||
                !gestures.accepts({id, ButtonAction::Pressed}, 1, false) ||
                !gestures.accepts({id, ButtonAction::ShortPress}, 1, false))
                return false;
        }
        // A second button is independent of the wake-only gesture. The next
        // Pressed replaces the old route even if its terminating event was lost.
        if (gestures.accepts({ButtonId::Plus, ButtonAction::Pressed}, 0, false, true) ||
            !gestures.accepts({ButtonId::Aux, ButtonAction::Pressed}, 0, false) ||
            !gestures.accepts({ButtonId::Aux, ButtonAction::LongPress}, 1, false) ||
            gestures.accepts({ButtonId::Plus, ButtonAction::Repeat}, 1, false) ||
            !gestures.accepts({ButtonId::Plus, ButtonAction::Pressed}, 1, false) ||
            !gestures.accepts({ButtonId::Plus, ButtonAction::Repeat}, 1, false))
            return false;

        ButtonState producer;
        ButtonAction action{};
        producer.reset(false, 0);
        producer.update(true, 10, false, action);
        if (!producer.update(true, 40, false, action))
            return false;
        producer.cancelGesture(); // Pressed failed to enqueue.
        return !producer.update(true, 3040, false, action) &&
               !producer.update(false, 3050, false, action) &&
               !producer.update(false, 3080, false, action);
    }

    inline bool interactionTiming()
    {
        using State = PresenceController::State;
        PresenceController controller;
        PresenceConfig config;
        config.inactivityTimeoutMs = 30000;
        config.staleTimeoutMs = 60000;
        controller.configure(config);
        constexpr uint64_t start = UINT64_MAX - 10000;
        uint32_t generation = 1;
        uint64_t absenceStarted = start;
        const auto absent = [&](uint64_t elapsed)
        {
            const auto now = start + elapsed;
            controller.observe({now, false, false, true, true, generation, absenceStarted}, now);
            controller.update(now);
        };
        absent(0);
        controller.noteActivity(start + 10000);
        absent(39999);
        if (controller.outputState() != State::Active)
            return false;
        controller.update(start + 40000);
        if (controller.outputState() != State::Dimmed)
            return false;
        controller.noteActivity(start + 40000);
        if (controller.outputState() != State::Active)
            return false;
        config.inactiveMode = PresenceInactiveMode::Off;
        controller.configure(config);
        absent(70000);
        if (controller.outputState() != State::Off)
            return false;
        controller.noteActivity(start + 70000);
        controller.noteActivity(start + 75000); // Recognised repeat while held.
        absent(104999);
        if (controller.outputState() != State::Active)
            return false;
        controller.update(start + 105000);
        if (controller.outputState() != State::Off)
            return false;
        controller.setInteractionOverride(true, start + 105000);
        controller.setInteractionOverride(true, start + 105100); // Overlay hands off to settings.
        if (controller.outputState() != State::Active ||
            controller.restrictBrightness(64, controller.outputState()) != 64)
            return false;
        controller.setInteractionOverride(false, start + 106000);
        absent(135999);
        if (controller.outputState() != State::Active)
            return false;
        controller.update(start + 136000);
        if (controller.outputState() != State::Off)
            return false;
        controller.observe({}, start + 136001);
        controller.noteActivity(start + 136002);
        if (controller.outputState() != State::Active)
            return false;
        ++generation;
        absenceStarted = start + 136003;
        absent(136003);
        return controller.outputState() == State::Active;
    }

    inline bool policy()
    {
        using State = PresenceController::State;
        using Reason = PresenceController::Reason;
        PresenceController controller;
        PresenceConfig config;
        config.staleTimeoutMs = 40000;
        config.inactivityTimeoutMs = 30000;
        controller.configure(config);
        constexpr uint64_t start = UINT64_MAX - 15000;
        controller.update(start);
        if (controller.state() != State::Active || controller.reason() != Reason::Initialising)
            return false;
        controller.observe({}, start);
        controller.update(start);
        if (controller.state() != State::Active || controller.reason() != Reason::Unavailable)
            return false;
        controller.observe({start, true, false, true, true, 1, 0}, start);
        controller.update(start);
        if (controller.state() != State::Active || controller.reason() != Reason::Present)
            return false;
        controller.observe({start, false, false, true, true, 2, start}, start);
        controller.observe({start + 20000, false, false, true, true, 2, start}, start + 20000);
        controller.update(start + 29999);
        if (controller.state() != State::Active)
            return false;
        config.retryIntervalMs = 1000;
        controller.configure(config);
        controller.update(start + 30000);
        if (controller.state() != State::Dimmed || controller.restrictBrightness(64, State::Dimmed) != 6 ||
            controller.restrictBrightness(1, State::Dimmed) != 1)
            return false;
        config.inactiveMode = PresenceInactiveMode::Off;
        controller.configure(config);
        controller.observe({start + 20000, false, false, false, true}, start + 31000);
        controller.update(start + 31000);
        if (controller.state() != State::Off || controller.restrictBrightness(255, State::Off) != 0 ||
            MatrixColor(255, 255, 255, 255).scaled(controller.restrictBrightness(255, State::Off)) != MatrixColors::Black)
            return false;
        controller.update(start + 60000);
        if (controller.state() != State::Active || controller.reason() != Reason::Stale)
            return false;
        controller.observe({start + 62000, false, false, true, true, 3, start + 62000}, start + 62000);
        controller.update(start + 91999);
        if (controller.state() != State::Active)
            return false;
        controller.update(start + 92000);
        if (controller.state() != State::Off)
            return false;
        controller.observe({start + 92001, false, true, true, true, 4, 0}, start + 92001);
        controller.update(start + 92001);
        if (controller.state() != State::Active || controller.reason() != Reason::Present)
            return false;
        controller.observe({start + 92002, false, false, true, true, 5, start + 92002}, start + 92002);
        controller.update(start + 122002);
        if (controller.state() != State::Off)
            return false;
        controller.observe({}, start + 122003);
        controller.update(start + 122003);
        if (controller.state() != State::Active || controller.reason() != Reason::Unavailable)
            return false;
        controller.observe({start + 122004, false, false, true, true, 6, start + 122004}, start + 122004);
        controller.update(start + 122004);
        if (controller.state() != State::Active)
            return false;
        config.enabled = false;
        controller.configure(config);
        controller.update(start + 152004);
        return controller.state() == State::Active && controller.reason() == Reason::Disabled;
    }

    inline bool presentation()
    {
        ContentPresentationConfig scroll;
        scroll.scrollMode = ScrollMode::Once;
        scroll.overflow = ContentOverflow::Scroll;
        scroll.scrollSpeed = 10;
        scroll.scrollStartDelayMs = 0;
        scroll.scrollEndDelayMs = 100;
        HorizontalScroller scroller;
        scroller.activate(0, true);
        scroller.beginPresentationFrame();
        const auto before = scroller.position(40, 27, 0, scroll, 500);
        scroller.framePresented(500);
        scroller.delay(10000);
        scroller.beginPresentationFrame();
        const auto resumed = scroller.position(40, 27, 0, scroll, 10500);
        scroller.framePresented(10500);
        const ViewDurationConfig timed{};
        const ViewDurationConfig content{ViewDurationPolicy::Content, 500, 5000};
        if (before.x != resumed.x || scroller.presentationComplete() ||
            timed.elapsed(10500 - 10000, 1000, false) ||
            content.elapsed(10500 - 10000, 1000, scroller.presentationComplete()))
            return false;
        scroller.beginPresentationFrame();
        scroller.position(40, 27, 0, scroll, 11300);
        scroller.framePresented(11300);
        scroller.beginPresentationFrame();
        scroller.position(40, 27, 0, scroll, 11400);
        scroller.framePresented(11400);
        return content.elapsed(1400, 1000, scroller.presentationComplete());
    }

    inline bool defaults()
    {
        ApplicationConfig config;
        ConfigurationDefaults::apply(config, ConfigurationProfile::Production);
        if (config.sensors.presence.inactivityTimeoutMs != 300000)
            return false;
        ConfigurationDefaults::apply(config, ConfigurationProfile::Wokwi);
        return config.sensors.presence.inactivityTimeoutMs == 30000 &&
               config.sensors.presence.dimBrightnessPercent == 10 &&
               config.sensors.presence.inactiveMode == PresenceInactiveMode::Dimmed;
    }
}
