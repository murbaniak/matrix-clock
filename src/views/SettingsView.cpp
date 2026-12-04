#include "SettingsView.h"

namespace
{
    using Type = MenuItemType;

    constexpr MenuItem DisplayItems[] = {
        {"brightnessMode", "Brightness Mode", Type::Enumeration},
        {"manualViewTimeout", "Manual View Timeout", Type::Numeric}
    };
    constexpr MenuItem ViewItems[] = {
        {"time", "Clock", Type::Information},
        {"date", "Date", Type::Information},
        {"indoor", "Indoor Temperature", Type::Information},
        {"outdoor", "Outdoor Temperature", Type::Information},
        {"scrolling", "Scrolling Text", Type::Information}
    };
    constexpr MenuItem TimeItems[] = {
        {"timeFormat", "Time Format", Type::Enumeration}
    };
    constexpr MenuItem SystemItems[] = {
        {"ipAddress", "IP Address", Type::Information},
        {"restart", "Restart", Type::ConfirmedAction},
        {"factoryReset", "Factory Reset", Type::ConfirmedAction},
        {"exit", "Exit", Type::Action, nullptr, MenuAction::Exit}
    };

    template<size_t N>
    constexpr MenuDefinition menu(const MenuItem (&items)[N])
    {
        return {items, N};
    }

    constexpr auto Display = menu(DisplayItems);
    constexpr auto Views = menu(ViewItems);
    constexpr auto Time = menu(TimeItems);
    constexpr auto System = menu(SystemItems);
    constexpr MenuItem RootItems[] = {
        {"display", "Display", Type::Submenu, &Display},
        {"views", "Views", Type::Submenu, &Views},
        {"time", "Time", Type::Submenu, &Time},
        {"system", "System", Type::Submenu, &System}
    };
    constexpr auto Root = menu(RootItems);
}

void SettingsView::onEnter(uint64_t nowMs)
{
    _navigation.reset(Root);
    _lastInteractionMs = nowMs;
    _unavailable = false;
    View::onEnter(nowMs);
}

bool SettingsView::modalExpired(uint64_t nowMs) const
{
    return nowMs - _lastInteractionMs >= _config.inactivityTimeoutMs;
}

MenuResult SettingsView::interact(MenuCommand command, uint64_t nowMs)
{
    _lastInteractionMs = nowMs;
    MenuResult result = MenuResult::Unchanged;
    switch (command)
    {
        case MenuCommand::Previous: result = _navigation.move(true); break;
        case MenuCommand::Next: result = _navigation.move(false); break;
        case MenuCommand::Enter: result = _navigation.activate(); break;
        case MenuCommand::Back: result = _navigation.back(); break;
    }

    const bool unavailable = result == MenuResult::Unavailable;
    if (result == MenuResult::Changed || _unavailable != unavailable)
        _scroller.activate(nowMs);
    _unavailable = unavailable;
    return result;
}

void SettingsView::render(Graphics& graphics, uint64_t nowMs)
{
    const auto* item = _navigation.selected();
    const char* label = _unavailable ? "NOT AVAILABLE" : item ? item->label : "EMPTY MENU";
    drawContent(graphics, label, (FrameBuffer::Height - graphics.getFontHeight()) / 2, nowMs);
}
