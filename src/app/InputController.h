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
    // Call during startup or from the display task.
    void setDoublePressEnabled(ButtonId id, bool enabled);
    void updateGestures(bool cutoffValid, uint32_t cutoffMs);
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
    uint64_t _gestureGeneration = 0;

    static constexpr uint8_t ButtonCount = static_cast<uint8_t>(ButtonId::Aux) + 1;
    struct PhysicalPress
    {
        uint32_t id = 0;
        bool active = false;
    };
    PhysicalPress _physicalPresses[ButtonCount]{};

    uint64_t synchronizeGestureContext();
    void dispatchGestures(const InputGestures::Result& result, uint64_t generation,
                          const ButtonEvent* physical = nullptr);
    void dispatchGesture(const ButtonEvent& button);
    void adjustBrightness(bool increase);
    void interactWithMenu(MenuCommand command, bool repeated = false);
};
