#pragma once

#include "InputAction.h"

class InputGestures
{
public:
    bool tracks(ButtonId id) const
    {
        const auto index = static_cast<uint8_t>(id);
        return index < ButtonCount && _gestures[index].route != Route::None;
    }

    bool accepts(const ButtonEvent& button, uint64_t generation, bool consumePress, bool wakeOnly = false)
    {
        const auto index = static_cast<uint8_t>(button.id);
        if (index >= ButtonCount)
            return false;

        auto& gesture = _gestures[index];
        if (button.action == ButtonAction::Pressed)
        {
            gesture = {generation, consumePress || wakeOnly ? Route::Suppressed : Route::Actionable};
            return !wakeOnly;
        }

        // AUX is independent of menu context but still needs a routed press.
        const bool accepted = gesture.route == Route::Actionable &&
            (button.id == ButtonId::Aux || gesture.generation == generation);
        if (button.action != ButtonAction::Repeat)
            gesture.route = Route::None;
        return accepted;
    }

private:
    static constexpr uint8_t ButtonCount = static_cast<uint8_t>(ButtonId::Aux) + 1;
    enum class Route : uint8_t { None, Suppressed, Actionable };
    struct Gesture
    {
        uint64_t generation = 0;
        Route route = Route::None;
    };
    Gesture _gestures[ButtonCount]{};
};
