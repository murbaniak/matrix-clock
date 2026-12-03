#include "InputController.h"

#include "AppEvents.h"
#include "../display/DisplayEngine.h"
#include "../views/SettingsView.h"

InputController::InputController(DisplayEngine& displayEngine, SettingsView& settingsView)
    : _displayEngine(displayEngine), _settingsView(settingsView)
{
}

void InputController::onEvent(const Event& event)
{
    ButtonEvent button{};
    if (event.id() != AppEvents::ButtonInput ||
        !event.getPayload(button) || button.id != ButtonId::Select)
    {
        return;
    }

    if (button.action == ButtonAction::ShortPress)
    {
        _displayEngine.advanceToNextView();
    }
    else if (button.action == ButtonAction::LongPress)
    {
        if (_displayEngine.isModalViewActive(_settingsView))
            _displayEngine.dismissModalView();
        else if (!_displayEngine.isModalViewActive())
            _displayEngine.activateModalView(_settingsView);
    }
}
