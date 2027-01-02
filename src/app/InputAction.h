#pragma once

#include "../services/ButtonStateData.h"

enum class InputAction : uint8_t
{
    None,
    AdvanceView,
    ToggleSettings,
    DismissOverlay,
    MoreBrightness,
    LessBrightness,
    OpenSettings,
    MenuPrevious,
    MenuNext,
    MenuEnter,
    MenuHoldEnter,
    MenuBack,
    CancelProvisioning,
    DismissTemporaryView
};

inline InputAction inputAction(const ButtonStateData& button, bool modalActive, bool settingsActive = false,
                               bool provisioningActive = false, bool temporaryActive = false)
{
    if (button.action == ButtonAction::DoublePress)
        return InputAction::None;

    if (provisioningActive)
        return button.id == ButtonId::Set && button.action == ButtonAction::ShortPress
            ? InputAction::CancelProvisioning : InputAction::None;

    if (settingsActive)
    {
        const bool shortPress = button.action == ButtonAction::ShortPress;
        const bool navigation = shortPress || button.action == ButtonAction::Repeat;
        if (button.id == ButtonId::Select)
        {
            if (shortPress)
                return InputAction::MenuBack;
            if (button.action == ButtonAction::LongPress)
                return InputAction::ToggleSettings;
        }
        if (button.id == ButtonId::Set)
        {
            if (shortPress)
                return InputAction::MenuEnter;
            if (button.action == ButtonAction::LongPress)
                return InputAction::MenuHoldEnter;
        }
        if (button.id == ButtonId::Plus && navigation)
            return InputAction::MenuPrevious;
        if (button.id == ButtonId::Minus && navigation)
            return InputAction::MenuNext;
        return InputAction::None;
    }

    if (button.id == ButtonId::Select)
    {
        if (button.action == ButtonAction::ShortPress && temporaryActive)
            return InputAction::DismissTemporaryView;
        if (button.action == ButtonAction::ShortPress && !modalActive)
            return InputAction::AdvanceView;
        if (button.action == ButtonAction::LongPress)
            return InputAction::ToggleSettings;
    }
    else if (button.id == ButtonId::Set)
    {
        if (button.action == ButtonAction::Pressed)
            return InputAction::DismissOverlay;
        if ((!modalActive || temporaryActive) &&
            (button.action == ButtonAction::ShortPress || button.action == ButtonAction::LongPress))
            return InputAction::OpenSettings;
    }
    else if (!modalActive &&
             (button.action == ButtonAction::ShortPress || button.action == ButtonAction::Repeat))
    {
        if (button.id == ButtonId::Plus)
            return InputAction::MoreBrightness;
        if (button.id == ButtonId::Minus)
            return InputAction::LessBrightness;
    }
    return InputAction::None;
}
