#pragma once

#include <cstring>
#include "../app/InputGestures.h"
#include "../display/PowerLimiter.h"
#include "../graphics/Font5x7.h"
#include "../views/SettingsView.h"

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
        const auto compare = [&](const char* label, int16_t x, uint64_t now)
        {
            const MatrixColor background(64, 0, 0, 0);
            graphics.clear(settings.backgroundColor());
            settings.render(graphics, now);
            reference.clear(background);
            reference.drawText(x, 1, label, MatrixColors::Cyan);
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

        if (settings.interact(MenuCommand::Enter, 920) != MenuResult::Unavailable ||
            !compare("NOT AVAILABLE", 0, 920) ||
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

    inline bool run()
    {
        return navigation() && routing() && view();
    }
}
