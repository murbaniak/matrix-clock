#pragma once

#include "InputAction.h"

class InputGestures
{
public:
    bool accepts(const ButtonEvent& button, uint64_t generation, bool consumePress)
    {
        const auto index = static_cast<uint8_t>(button.id);
        if (index >= ButtonCount)
            return false;

        // AUX keeps its existing reboot behavior in every context.
        if (button.id == ButtonId::Aux)
            return true;

        auto& gesture = _gestures[index];
        if (button.action == ButtonAction::Pressed)
        {
            gesture = {generation, !consumePress};
            return true;
        }

        const bool accepted = gesture.active && gesture.generation == generation;
        if (button.action != ButtonAction::Repeat)
            gesture.active = false;
        return accepted;
    }

private:
    static constexpr uint8_t ButtonCount = static_cast<uint8_t>(ButtonId::Aux) + 1;
    struct Gesture
    {
        uint64_t generation = 0;
        bool active = false;
    };
    Gesture _gestures[ButtonCount]{};
};
