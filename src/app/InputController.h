#pragma once

#include "../events/EventListener.h"
#include "InputGestures.h"
#include "../config/BrightnessConfig.h"
#include "../config/BrightnessOverlayConfig.h"

class BrightnessChanges;
class DisplayEngine;
class SettingsView;
enum class MenuCommand : uint8_t;

class InputController : public EventListener
{
public:
    InputController(DisplayEngine& displayEngine, SettingsView& settingsView, BrightnessChanges& changes,
                    void (*applyDisplaySettings)());
    void configureBrightness(const BrightnessConfig& brightness, const BrightnessOverlayConfig& overlay);
    void configureBrightnessOverlay(const BrightnessOverlayConfig& overlay);
    void onEvent(const Event& event) override;

private:
    DisplayEngine& _displayEngine;
    SettingsView& _settingsView;
    BrightnessChanges& _changes;
    void (*_applyDisplaySettings)();
    BrightnessMode _brightnessMode = BrightnessMode::Automatic;
    uint8_t _manualPercent = 25;
    uint8_t _automaticCorrectionPercent = AutomaticCorrection::Default;
    BrightnessOverlayConfig _brightnessOverlay;

    InputGestures _gestures;

    void adjustBrightness(bool increase);
    void interactWithMenu(MenuCommand command, bool repeated = false);
};
