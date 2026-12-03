#pragma once

#include "../events/EventListener.h"

class DisplayEngine;
class SettingsView;

class InputController : public EventListener
{
public:
    InputController(DisplayEngine& displayEngine, SettingsView& settingsView);
    void onEvent(const Event& event) override;

private:
    DisplayEngine& _displayEngine;
    SettingsView& _settingsView;
};
