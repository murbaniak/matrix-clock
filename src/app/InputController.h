#pragma once

#include "../events/EventListener.h"
#include "../config/BrightnessConfig.h"
#include "../config/BrightnessOverlayConfig.h"

class BrightnessChanges;
class DisplayEngine;
class SettingsView;

class InputController : public EventListener
{
public:
    InputController(DisplayEngine& displayEngine, SettingsView& settingsView, BrightnessChanges& changes);
    void configureBrightness(const BrightnessConfig& brightness, const BrightnessOverlayConfig& overlay);
    void onEvent(const Event& event) override;

private:
    DisplayEngine& _displayEngine;
    SettingsView& _settingsView;
    BrightnessChanges& _changes;
    BrightnessMode _brightnessMode = BrightnessMode::Automatic;
    uint8_t _manualPercent = 25;
    uint8_t _automaticCorrectionPercent = 100;
    BrightnessOverlayConfig _brightnessOverlay;

    void adjustBrightness(bool increase);
};
