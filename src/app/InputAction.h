#pragma once

#include "../services/ButtonEvent.h"

enum class InputAction : uint8_t
{
    None,
    AdvanceView,
    ToggleSettings,
    DismissOverlay,
    MoreBrightness,
    LessBrightness,
    TemporaryRestart
};

inline InputAction inputAction(const ButtonEvent& button, bool modalActive)
{
    // Temporary persistence validation gesture. Remove during final development.
    if (button.id == ButtonId::Aux && button.action == ButtonAction::LongPress)
        return InputAction::TemporaryRestart;

    if (button.id == ButtonId::Select)
    {
        if (button.action == ButtonAction::ShortPress && !modalActive)
            return InputAction::AdvanceView;
        if (button.action == ButtonAction::LongPress)
            return InputAction::ToggleSettings;
    }
    else if (button.id == ButtonId::Set && button.action == ButtonAction::Pressed)
    {
        return InputAction::DismissOverlay;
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
