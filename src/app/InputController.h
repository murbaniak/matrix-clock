#pragma once

#include "../events/EventListener.h"
#include "InputGestures.h"
#include "../config/AuxButtonConfig.h"
#include "../config/BrightnessConfig.h"
#include "../config/BrightnessOverlayConfig.h"

class BrightnessChanges;
class ConfigurationManager;
class DisplayEngine;
class SettingsMailbox;
class SettingsView;
class WeatherService;
struct SettingsRequest;
enum class MenuCommand : uint8_t;

class InputController : public EventListener, public SchedulerEventListener
{
public:
    InputController(DisplayEngine& displayEngine, SettingsView& settingsView, SettingsMailbox& settingsMailbox,
                    BrightnessChanges& changes, WeatherService& weatherService,
                    void (*applyDisplaySettings)(), const ConfigurationManager& configurationManager);
    void configureBrightness(const BrightnessConfig& brightness, const BrightnessOverlayConfig& overlay);
    void configureBrightnessOverlay(const BrightnessOverlayConfig& overlay);
    // Call during startup or from the display task.
    void setDoublePressEnabled(ButtonId id, bool enabled);
    // Call during startup or from the display task.
    bool synchronizeAuxConfig();
    void updateGestures(bool cutoffValid, uint32_t cutoffMs);
    void onEvent(const Event& event) override;
    void onNotification(const NotificationContext& context) override;

private:
    DisplayEngine& _displayEngine;
    SettingsView& _settingsView;
    SettingsMailbox& _settingsMailbox;
    BrightnessChanges& _changes;
    WeatherService& _weatherService;
    void (*_applyDisplaySettings)();
    const ConfigurationManager& _configurationManager;
    BrightnessMode _brightnessMode = BrightnessMode::Automatic;
    uint8_t _manualPercent = 25;
    uint8_t _automaticCorrectionPercent = AutomaticCorrection::Default;
    BrightnessOverlayConfig _brightnessOverlay;

    InputGestures _gestures;
    uint64_t _gestureGeneration = 0;
    AuxButtonConfig _auxConfig;
    uint32_t _auxGeneration = 0;
    uint32_t _auxSettingsRequestId = 0;
    bool _auxConfigReady = false;
    enum class AuxSettingsTransaction : uint8_t { None, BrightnessMode, Restart };
    AuxSettingsTransaction _auxSettingsTransaction = AuxSettingsTransaction::None;

    static constexpr uint8_t ButtonCount = static_cast<uint8_t>(ButtonId::Aux) + 1;
    struct PhysicalPress
    {
        uint32_t id = 0;
        bool active = false;
    };
    PhysicalPress _physicalPresses[ButtonCount]{};

    uint64_t synchronizeGestureContext();
    void dispatchGestures(const InputGestures::Result& result, uint64_t generation,
                          const ButtonStateData* physical = nullptr);
    void dispatchGesture(const ButtonStateData& button, bool toggleDisplayOnly);
    const AuxActionAssignment* admitAuxAction(const ButtonStateData& button, bool toggleDisplayOnly) const;
    void dispatchAuxAction(const AuxActionAssignment& assignment);
    void adjustBrightness(bool increase);
    bool toggleBrightnessMode();
    bool requestRestart();
    bool submitAuxSettingsRequest(SettingsRequest request);
    void interactWithMenu(MenuCommand command, bool repeated = false);
};
