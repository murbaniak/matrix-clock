#include "DisplayController.h"

#include <Arduino.h>
#include <cstring>

#include "../app/AppEvents.h"

DisplayController::DisplayController(
    DisplayEngine& displayEngine
)
    : _displayEngine(displayEngine)
{
}

void DisplayController::onEvent(
    const Event& event
)
{
    switch (event.id())
    {
        case AppEvents::ModalActivationRequested:
        {
            AppEvents::ModalActivationPayload payload{};

            if (!event.getPayload(payload))
            {
                return;
            }

            // Reject unterminated identifiers.

            if (std::memchr(
                    payload.viewId,
                    '\0',
                    sizeof(payload.viewId)
                ) == nullptr)
            {
                return;
            }

            if (!_displayEngine.activateModalView(
                    payload.viewId))
            {
                Serial.println(
                    "[DISPLAY CTRL] Modal activation failed"
                );
            }

            break;
        }

        case AppEvents::ModalDismissalRequested:
        {
            AppEvents::ModalDismissalPayload payload{};

            if (!event.getPayload(payload))
            {
                return;
            }

            if (!_displayEngine.dismissModalView())
            {
                Serial.println(
                    "[DISPLAY CTRL] Modal dismissal failed"
                );
            }

            break;
        }

        default:
            break;
    }
}