#pragma once

#include <cstring>
#include "../app/InputGestures.h"
#include "../display/PowerLimiter.h"
#include "../display/DisplaySequence.h"
#include "../services/LocalAddress.h"
#include "../views/ClockHour.h"
#include "../graphics/Font5x7.h"
#include "../views/SettingsView.h"
#include "../views/AmbientLightText.h"
#include "../app/SettingsMailbox.h"
#include "../app/AppEvents.h"

namespace SettingsMenuTest
{
    inline bool navigation()
    {
        MenuNavigation nav;
        const MenuDefinition empty{nullptr, 2};
        nav.reset(empty);
        if (nav.selected() || nav.move(false) != MenuResult::Unchanged ||
            nav.activate() != MenuResult::Unchanged || nav.back() != MenuResult::Exit)
            return false;

        const MenuItem leaf[] = {{"leaf", "Leaf", MenuItemType::Numeric}};
        const MenuDefinition children{leaf, 1};
        const MenuItem middle[] = {{"child", "Child", MenuItemType::Submenu, &children}};
        const MenuDefinition submenu{middle, 1};
        const MenuItem items[] = {
            {"first", "First", MenuItemType::Information},
            {"skip", "Skip", MenuItemType::Information, nullptr, MenuAction::None, [] { return false; }},
            {"sub", "Sub", MenuItemType::Submenu, &submenu},
            {"exit", "Exit", MenuItemType::Action, nullptr, MenuAction::Exit}
        };
        const MenuDefinition root{items, 4};
        nav.reset(root);
        if (nav.selected() != &items[0] || nav.move(true) != MenuResult::Changed ||
            nav.activate() != MenuResult::Exit || nav.move(false) != MenuResult::Changed ||
            nav.selected() != &items[0] || nav.move(false) != MenuResult::Changed ||
            nav.selected() != &items[2] || nav.activate() != MenuResult::Changed ||
            nav.activate() != MenuResult::Changed || nav.selected() != leaf ||
            nav.activate() != MenuResult::Unavailable || nav.back() != MenuResult::Changed ||
            nav.back() != MenuResult::Changed || nav.selected() != &items[2])
            return false;

        MenuDefinition cycle{};
        const MenuItem link{"link", "Link", MenuItemType::Submenu, &cycle};
        cycle = {&link, 1};
        nav.reset(cycle);
        for (size_t i = 1; i < MenuNavigation::MaxDepth; ++i)
            if (nav.activate() != MenuResult::Changed)
                return false;
        return nav.activate() == MenuResult::Unavailable && nav.selected() == &link;
    }

    inline bool routing()
    {
        InputGestures gestures;
        const ButtonEvent plusDown{ButtonId::Plus, ButtonAction::Pressed};
        const ButtonEvent plusRepeat{ButtonId::Plus, ButtonAction::Repeat};
        const ButtonEvent setDown{ButtonId::Set, ButtonAction::Pressed};
        const ButtonEvent setShort{ButtonId::Set, ButtonAction::ShortPress};
        return inputAction(plusRepeat, false) == InputAction::MoreBrightness &&
               inputAction(plusRepeat, true, true) == InputAction::MenuPrevious &&
               inputAction({ButtonId::Minus, ButtonAction::Repeat}, true, true) == InputAction::MenuNext &&
               inputAction({ButtonId::Select, ButtonAction::ShortPress}, true, true) == InputAction::MenuBack &&
               inputAction({ButtonId::Select, ButtonAction::LongPress}, true, true) == InputAction::ToggleSettings &&
               inputAction(setShort, false) == InputAction::OpenSettings &&
               inputAction(setShort, true, true) == InputAction::MenuEnter &&
               inputAction({ButtonId::Aux, ButtonAction::LongPress}, true, true) == InputAction::TemporaryRestart &&
               gestures.accepts(plusDown, 0, false) && gestures.accepts(plusRepeat, 0, false) &&
               !gestures.accepts(plusRepeat, 1, false) && !gestures.accepts(plusRepeat, 2, false) &&
               gestures.accepts(setDown, 2, true) && !gestures.accepts(setShort, 2, false) &&
               gestures.accepts(setDown, 2, false) && gestures.accepts(setShort, 2, false) &&
               !gestures.accepts(setShort, 2, false);
    }

    inline bool view()
    {
        FrameBuffer buffer;
        FrameBuffer expected;
        Graphics graphics(buffer);
        Graphics reference(expected);
        Font5x7 font;
        graphics.setFont(font);
        reference.setFont(font);

        SettingsView settings;
        SettingsMenuConfig config;
        config.inactivityTimeoutMs = 2000;
        config.appearance.backgroundColor = MatrixColors::Red;
        config.appearance.backgroundBrightness = 64;
        settings.configure(config);
        settings.onEnter(0);
        const auto compare = [&](const char* label, int16_t x, uint64_t now, MatrixColor color = MatrixColors::Cyan)
        {
            const MatrixColor background(64, 0, 0, 0);
            graphics.clear(settings.backgroundColor());
            settings.render(graphics, now);
            reference.clear(background);
            reference.drawText(x, 1, label, color);
            for (size_t i = 0; i < FrameBuffer::PixelCount; ++i)
                if (buffer.data()[i] != expected.data()[i])
                    return false;
            return true;
        };

        if (!compare("Display", 0, 0) || !compare("Display", -1, 600) ||
            !compare("Display", -2, 700) || settings.modalExpired(1999) ||
            !settings.modalExpired(2000))
            return false;

        if (settings.interact(MenuCommand::Next, 800) != MenuResult::Changed ||
            !compare("Views", 0, 800) || settings.modalExpired(2799) ||
            !settings.modalExpired(2800) ||
            settings.interact(MenuCommand::Enter, 900) != MenuResult::Changed ||
            settings.interact(MenuCommand::Next, 910) != MenuResult::Changed ||
            !compare("Date", (FrameBuffer::Width - reference.measureText("Date")) / 2, 910))
            return false;

        if (settings.interact(MenuCommand::Enter, 920) != MenuResult::Changed ||
            !compare("Date: AUTO", 0, 920,
                     config.editingForegroundColor) ||
            settings.interact(MenuCommand::Back, 925) != MenuResult::Changed ||
            settings.interact(MenuCommand::Back, 930) != MenuResult::Changed ||
            !compare("Views", 0, 930) ||
            settings.interact(MenuCommand::Back, 940) != MenuResult::Exit)
            return false;

        settings.onEnter(UINT64_MAX - 999);
        if (settings.modalExpired(999) || !settings.modalExpired(1000))
            return false;
        settings.onEnter(1100);
        if (!compare("Display", 0, 1100) ||
            settings.interact(MenuCommand::Previous, 1120) != MenuResult::Changed ||
            settings.interact(MenuCommand::Enter, 1130) != MenuResult::Changed ||
            settings.interact(MenuCommand::Previous, 1140) != MenuResult::Changed ||
            settings.interact(MenuCommand::Enter, 1150) != MenuResult::Exit)
            return false;

        PowerConfig power;
        power.currentLimitMa = 300;
        return PowerLimiter(power).evaluate(buffer, 255).effectiveBrightness < 255;
    }

    inline bool productionBindings()
    {
        if (clockHour(0, false) != 12 || clockHour(12, false) != 12 ||
            clockHour(9, false) != 9 || clockHour(13, false) != 1 ||
            clockHour(21, false) != 9 || clockHour(23, false) != 11 ||
            clockHour(0, true) != 0 || clockHour(23, true) != 23)
            return false;

        char address[16];
        formatLocalAddress(0, address, sizeof(address));
        if (std::strcmp(address, "DISCONNECTED"))
            return false;
        formatLocalAddress(0xC0A801FE, address, sizeof(address));
        if (std::strcmp(address, "192.168.1.254"))
            return false;
        formatLocalAddress(0x0A000101, address, sizeof(address));
        if (std::strcmp(address, "10.0.1.1"))
            return false;

        const ConfirmationBinding reset{"RESET", true, nullptr, SystemOperation::FactoryReset};
        ActionConfirmation confirmation;
        confirmation.begin(reset);
        if (confirmation.selectedYes() || confirmation.confirm(true))
            return false;
        confirmation.select(true);
        if (confirmation.confirm(false) || !confirmation.confirm(true) || confirmation.confirm(true))
            return false;

        SettingsView clock;
        SettingsView date;
        ViewRegistry registry;
        DisplaySequence sequence(registry);
        if (!registry.registerView("time", clock) || !registry.registerView("date", date) ||
            !sequence.addEntry("time", 1000) || !sequence.addEntry("date", 0))
            return false;
        size_t index = 0;
        static_cast<View&>(clock).setMode(ViewMode::Off);
        static_cast<View&>(date).setMode(ViewMode::Manual);
        if (!sequence.isValid() || sequence.findNextAvailableEntry(0, SequenceSelection::Automatic, index) ||
            !sequence.findNextAvailableEntry(0, SequenceSelection::Manual, index) || index != 1 ||
            sequence.getEntry(0)->durationMs != 1000 || registry.findView("time") != &clock)
            return false;
        static_cast<View&>(clock).setMode(ViewMode::Auto);
        return sequence.findNextAvailableEntry(0, SequenceSelection::Automatic, index) && index == 0;
    }

    inline bool sensors()
    {
        SettingsView settings;
        SettingsMailbox mailbox;
        ApplicationConfig config;
        auto values = EditableSettings::from(config);
        settings.configure({}, values, &mailbox);
        settings.onEnter(0);
        uint64_t now = 0;
        const auto command = [&](MenuCommand action) { return settings.interact(action, ++now); };
        const auto move = [&] { return command(MenuCommand::Next) == MenuResult::Changed; };
        const auto enter = [&] { return command(MenuCommand::Enter) == MenuResult::Changed; };
        const auto edit = [&](SettingProperty property, const SettingValue& expected)
        {
            if (!enter())
                return false;
            command(MenuCommand::Previous);
            command(MenuCommand::Enter);
            SettingsRequest request;
            if (!mailbox.take(request) || request.change.property != property ||
                request.change.original != values.get(property) || request.change.proposed != expected ||
                !values.set(property, request.change.proposed))
                return false;
            settings.receive({request.id, ConfigurationUpdateResult::Success, values}, ++now);
            return true;
        };
        if (!move() || !move() || !move() || !enter() || !enter())
            return false;
        // Cancel and confirm an unchanged draft without submitting.
        SettingsRequest ignored;
        if (!enter())
            return false;
        command(MenuCommand::Previous);
        command(MenuCommand::Back);
        if (mailbox.take(ignored) || !enter())
            return false;
        command(MenuCommand::Enter);
        if (mailbox.take(ignored) || !edit(SettingProperty::PresenceEnabled, false) ||
            move() || !edit(SettingProperty::PresenceEnabled, true) ||
            !move() || !edit(SettingProperty::PresenceInactivityTimeout, uint32_t{330000}) ||
            !move() || !move() || !edit(SettingProperty::PresenceDimBrightness, uint32_t{15}))
            return false;

        // A changed snapshot can hide the selected item. Reconcile to Enabled.
        values.presenceEnabled = false;
        settings.receive({0, ConfigurationUpdateResult::Success, values}, ++now);
        if (move() || !edit(SettingProperty::PresenceEnabled, true) || !move() || !move() ||
            !edit(SettingProperty::PresenceInactiveMode, ChoiceValue{1}) ||
            !move() || !edit(SettingProperty::PresenceEnabled, false))
            return false;
        command(MenuCommand::Back);
        if (!move() || !enter() || !edit(SettingProperty::AmbientLightEnabled, false) ||
            !move() || !enter() || mailbox.take(ignored))
            return false;
        command(MenuCommand::Back);
        if (!move() || !edit(SettingProperty::AmbientLightEnabled, true))
            return false;
        values.apply(config);
        return !config.sensors.presence.enabled && config.sensors.presence.inactivityTimeoutMs == 330000 &&
               config.sensors.presence.inactiveMode == PresenceInactiveMode::Off &&
               config.sensors.presence.dimBrightnessPercent == 15 && config.sensors.ambientLight.enabled &&
               config.display.brightness.mode == BrightnessMode::Automatic;
    }

    inline bool ambientText()
    {
        const auto formatted = [](AmbientLightMeasurement sample, bool enabled, uint64_t now, const char* expected)
        {
            char value[24]{};
            formatAmbientLight(sample, enabled, 3000, now, value, sizeof(value));
            return std::strcmp(value, expected) == 0;
        };
        return formatted({10, 0, true, true}, true, 3009, "0.0 LX") &&
               formatted({10, 0, true, true}, true, 3010, "STALE") &&
               formatted({10, 123.24f, true, true}, true, 11, "123.2 LX") &&
               formatted({10, 0, true, true}, false, 10, "OFF") &&
               formatted({}, true, 10, "UNAVAILABLE") &&
               formatted({10, 0, false, true}, true, 11, "INVALID");
    }

    inline bool liveAmbient()
    {
        SettingsView settings;
        settings.configure({});
        settings.onEnter(0);
        for (const auto action : {MenuCommand::Previous, MenuCommand::Previous, MenuCommand::Enter,
                                  MenuCommand::Next, MenuCommand::Enter, MenuCommand::Next, MenuCommand::Enter})
            if (settings.interact(action, 0) != MenuResult::Changed)
                return false;

        FrameBuffer actual;
        FrameBuffer expected;
        Font5x7 font;
        Graphics graphics(actual);
        Graphics reference(expected);
        graphics.setFont(font);
        reference.setFont(font);
        const auto matches = [&](const char* text, int16_t x, uint64_t now)
        {
            graphics.clear(settings.backgroundColor());
            settings.render(graphics, now);
            reference.clear(MatrixColors::Black);
            reference.drawText(x, 1, text, MatrixColors::Cyan);
            for (size_t i = 0; i < FrameBuffer::PixelCount; ++i)
                if (actual.data()[i] != expected.data()[i])
                    return false;
            return true;
        };
        settings.onEvent(AppEvents::createAmbientLightChanged({50, 0, true, true}));
        if (!matches("Light Level: 0.0 LX", 0, 100))
            return false;
        settings.onEvent(AppEvents::createAmbientLightChanged({650, 0, true, true}));
        if (!matches("Light Level: 0.0 LX", -2, 700))
            return false;
        settings.onEvent(AppEvents::createAmbientLightChanged({750, 120, true, true}));
        return matches("Light Level: 120.0 LX", 0, 800) &&
               matches("Light Level: STALE", 0, 3750);
    }

    inline bool provisioningAction()
    {
        SettingsView settings;
        static unsigned requests = 0;
        requests = 0;
        settings.setWiFiSetupRequester([] { ++requests; return true; });
        settings.onEnter(0);
        uint64_t now = 0;
        const auto command = [&](MenuCommand value) { return settings.interact(value, ++now); };
        command(MenuCommand::Previous); // System
        command(MenuCommand::Enter);
        command(MenuCommand::Next); // Wi-Fi Setup, after IP Address
        if (command(MenuCommand::Enter) != MenuResult::Changed)
            return false;
        command(MenuCommand::Enter); // Default No
        if (requests || command(MenuCommand::Enter) != MenuResult::Changed)
            return false;
        command(MenuCommand::Next); // Yes
        command(MenuCommand::HoldEnter);
        if (requests)
            return false;
        command(MenuCommand::Enter);
        return requests == 1;
    }

    inline bool run()
    {
        return navigation() && routing() && view() && productionBindings() && sensors() &&
               ambientText() && liveAmbient() && provisioningAction();
    }
}
