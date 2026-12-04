#include "SettingsView.h"

#include <cstdio>
#include <Arduino.h>
#include "../app/SettingsMailbox.h"
#include "../config/ConfigurationLimits.h"

namespace
{
    using Type = MenuItemType;

    constexpr EditorChoice BrightnessChoices[] = {
        {{static_cast<uint8_t>(BrightnessMode::Manual)}, "MANUAL"},
        {{static_cast<uint8_t>(BrightnessMode::Automatic)}, "AUTO"}
    };
    constexpr EditorBinding BrightnessEditor{
        SettingProperty::BrightnessMode, EditorType::Enumeration, BrightnessChoices, 2
    };
    constexpr EditorBinding TimeoutEditor{
        SettingProperty::ManualViewTimeout, EditorType::Numeric, nullptr, 0, 1, UINT32_MAX, 1000, "ms"
    };
    constexpr EditorBinding BlinkEditor{SettingProperty::BlinkColon, EditorType::Boolean};

    void schemaInformation(char* output, size_t size)
    {
        std::snprintf(output, size, "%u", static_cast<unsigned>(ConfigurationLimits::SchemaVersion));
    }

    void confirmCheck() { Serial.println("[SETTINGS] Confirmation check executed"); }
    constexpr ConfirmationBinding Check{"RUN CHECK", false, confirmCheck};
    constexpr ConfirmationBinding HoldCheck{"HOLD SET", true, confirmCheck};

    constexpr MenuItem DisplayItems[] = {
        {"brightnessMode", "Brightness Mode", Type::Enumeration, nullptr, MenuAction::None,
         nullptr, &BrightnessEditor},
        {"manualViewTimeout", "Manual View Timeout", Type::Numeric, nullptr, MenuAction::None,
         nullptr, &TimeoutEditor}
    };
    constexpr MenuItem ViewItems[] = {
        {"time", "Clock", Type::Information},
        {"date", "Date", Type::Information},
        {"indoor", "Indoor Temperature", Type::Information},
        {"outdoor", "Outdoor Temperature", Type::Information},
        {"scrolling", "Scrolling Text", Type::Information}
    };
    constexpr MenuItem TimeItems[] = {
        {"timeFormat", "Time Format", Type::Enumeration},
        {"blinkColon", "Blink Colon", Type::Boolean, nullptr, MenuAction::None, nullptr, &BlinkEditor}
    };
    constexpr MenuItem SystemItems[] = {
        {"ipAddress", "IP Address", Type::Information},
        {"restart", "Restart", Type::ConfirmedAction},
        {"factoryReset", "Factory Reset", Type::ConfirmedAction},
        {"schema", "Schema", Type::Information, nullptr, MenuAction::None, nullptr, nullptr,
         schemaInformation},
        {"confirmCheck", "Confirm Check", Type::ConfirmedAction, nullptr, MenuAction::None,
         nullptr, nullptr, nullptr, &Check},
        {"holdCheck", "Hold Check", Type::ConfirmedAction, nullptr, MenuAction::None,
         nullptr, nullptr, nullptr, &HoldCheck},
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

void SettingsView::configure(const SettingsMenuConfig& config, EditableSettings values,
                             SettingsMailbox* mailbox)
{
    _config = config;
    _values = values;
    _mailbox = mailbox;
}

void SettingsView::onEnter(uint64_t nowMs)
{
    _navigation.reset(Root);
    _lastInteractionMs = nowMs;
    setMode(Mode::Navigate, nowMs);
}

void SettingsView::onExit(uint64_t nowMs)
{
    cancelDraft();
    setMode(Mode::Navigate, nowMs);
}

void SettingsView::cancelDraft()
{
    if (_binding && _binding->preview)
        _binding->preview(_values.get(_binding->property), true);
    _confirmation.cancel();
}

void SettingsView::setMode(Mode mode, uint64_t nowMs)
{
    _mode = mode;
    ++_editorGeneration;
    _feedback = nullptr;
    _scroller.activate(nowMs);
    if (mode == Mode::Navigate)
    {
        _binding = nullptr;
        _pendingRequest = 0;
    }
}

void SettingsView::feedback(const char* label, uint64_t nowMs)
{
    if (_feedback != label)
    {
        _feedback = label;
        _scroller.activate(nowMs);
    }
}

bool SettingsView::modalExpired(uint64_t nowMs) const
{
    return nowMs - _lastInteractionMs >= _config.inactivityTimeoutMs;
}

MenuResult SettingsView::navigate(MenuCommand command, uint64_t nowMs)
{
    feedback(nullptr, nowMs);
    MenuResult result = MenuResult::Unchanged;
    switch (command)
    {
        case MenuCommand::Previous: result = _navigation.move(true); break;
        case MenuCommand::Next: result = _navigation.move(false); break;
        case MenuCommand::Back: result = _navigation.back(); break;
        case MenuCommand::Enter:
        {
            const auto* item = _navigation.selected();
            if (item && item->editor)
            {
                if (!_editor.begin(*item->editor, _values.get(item->editor->property)))
                {
                    feedback("INVALID VALUE", nowMs);
                    return MenuResult::Unavailable;
                }
                _binding = item->editor;
                setMode(Mode::Edit, nowMs);
                return MenuResult::Changed;
            }
            if (item && item->type == Type::Information && item->information)
            {
                setMode(Mode::Information, nowMs);
                return MenuResult::Changed;
            }
            if (item && item->type == Type::ConfirmedAction && item->confirmation)
            {
                _confirmation.begin(*item->confirmation);
                setMode(Mode::Confirm, nowMs);
                return MenuResult::Changed;
            }
            result = _navigation.activate();
            break;
        }
        case MenuCommand::HoldEnter: break;
    }

    if (result == MenuResult::Changed)
        _scroller.activate(nowMs);
    if (result == MenuResult::Unavailable)
        feedback("NOT AVAILABLE", nowMs);
    return result;
}

void SettingsView::confirmEdit(uint64_t nowMs)
{
    if (!_editor.changed())
    {
        cancelDraft();
        setMode(Mode::Navigate, nowMs);
        return;
    }

    if (++_nextRequest == 0)
        ++_nextRequest;

    if (!_mailbox || !_mailbox->submit({_nextRequest, _editor.change()}))
    {
        feedback("BUSY", nowMs);
        Serial.println("[SETTINGS] Could not submit configuration update");
        return;
    }

    _pendingRequest = _nextRequest;
    setMode(Mode::Pending, nowMs);
}

MenuResult SettingsView::interact(MenuCommand command, uint64_t nowMs, bool repeated)
{
    _lastInteractionMs = nowMs;
    if (_mode == Mode::Navigate)
        return navigate(command, nowMs);
    if (_mode == Mode::Pending)
        return MenuResult::Unchanged;

    if (command == MenuCommand::Back)
    {
        cancelDraft();
        setMode(Mode::Navigate, nowMs);
        return MenuResult::Changed;
    }

    if (_mode == Mode::Confirm)
    {
        if (command == MenuCommand::Next || command == MenuCommand::Previous)
        {
            if (!repeated && _confirmation.select(command == MenuCommand::Previous))
                _scroller.activate(nowMs);
        }
        else if (command == MenuCommand::Enter || command == MenuCommand::HoldEnter)
        {
            if (!_confirmation.selectedYes())
            {
                _confirmation.cancel();
                setMode(Mode::Navigate, nowMs);
            }
            else if (_confirmation.confirm(command == MenuCommand::HoldEnter))
            {
                setMode(Mode::Navigate, nowMs);
                feedback("CHECK OK", nowMs);
            }
        }
    }
    else if (_mode == Mode::Edit)
    {
        if (command == MenuCommand::Enter)
            confirmEdit(nowMs);
        else if ((command == MenuCommand::Next || command == MenuCommand::Previous) &&
                 _editor.move(command == MenuCommand::Previous, repeated))
        {
            feedback(nullptr, nowMs);
            if (_binding->preview)
                _binding->preview(_editor.draft(), false);
            _scroller.activate(nowMs);
        }
    }
    return MenuResult::Unchanged;
}

void SettingsView::receive(const SettingsResult& result, uint64_t nowMs)
{
    _values = result.values;
    if (_mode != Mode::Pending || result.id != _pendingRequest)
        return;

    _pendingRequest = 0;
    if (result.status == ConfigurationUpdateResult::Success)
    {
        cancelDraft();
        setMode(Mode::Navigate, nowMs);
        feedback("APPLIED", nowMs);
    }
    else
    {
        if (_binding && _binding->preview)
            _binding->preview(_values.get(_binding->property), true);
        setMode(Mode::Edit, nowMs);
        if (result.status == ConfigurationUpdateResult::RevisionConflict)
            feedback("CONFLICT", nowMs);
        else if (result.status == ConfigurationUpdateResult::ValidationFailed)
            feedback("INVALID VALUE", nowMs);
        else
            feedback("UPDATE FAILED", nowMs);
    }
}

void SettingsView::render(Graphics& graphics, uint64_t nowMs)
{
    const auto* item = _navigation.selected();
    const char* label = _feedback ? _feedback : item ? item->label : "EMPTY MENU";
    char content[64]{};
    char value[24]{};
    if (!_feedback)
    {
        if (_mode == Mode::Edit)
            std::snprintf(content, sizeof(content), "%s: %s", label, _editor.label(value, sizeof(value)));
        else if (_mode == Mode::Confirm)
            std::snprintf(content, sizeof(content), "%s: %s", _confirmation.label(),
                          _confirmation.selectedYes() ? "YES" : "NO");
        else if (_mode == Mode::Information && item && item->information)
        {
            item->information(value, sizeof(value));
            std::snprintf(content, sizeof(content), "%s: %s", label, value);
        }
        else if (_mode == Mode::Pending)
            label = "APPLYING";
    }

    const auto& appearance = _config.appearance;
    const auto color = _mode == Mode::Edit || _mode == Mode::Confirm || _mode == Mode::Pending
        ? _config.editingForegroundColor : appearance.foregroundColor;
    const ContentRun run{*content ? content : label, color.scaled(appearance.foregroundBrightness)};
    graphics.drawContent(0, FrameBuffer::Width, (FrameBuffer::Height - graphics.getFontHeight()) / 2,
                         &run, 1, _scroller, appearance.presentation, nowMs);
}
