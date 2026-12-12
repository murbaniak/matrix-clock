#include "InputController.h"

#include <Arduino.h>
#include <cstdio>
#include <esp_timer.h>
#include "AppEvents.h"
#include "InputAction.h"
#include "../config/BrightnessChanges.h"
#include "../display/BrightnessAdjustment.h"
#include "../display/DisplayEngine.h"
#include "../graphics/FontSymbols.h"
#include "../views/SettingsView.h"

InputController::InputController(DisplayEngine& displayEngine, SettingsView& settingsView,
                                 BrightnessChanges& changes, void (*applyDisplaySettings)())
    : _displayEngine(displayEngine), _settingsView(settingsView), _changes(changes),
      _applyDisplaySettings(applyDisplaySettings)
{
}

void InputController::configureBrightness(const BrightnessConfig& brightness,
                                          const BrightnessOverlayConfig& overlay)
{
    _brightnessMode = brightness.mode;
    _manualPercent = brightness.manualPercent;
    _automaticCorrectionPercent = brightness.automaticCorrectionPercent;
    _brightnessOverlay = overlay;
}

void InputController::configureBrightnessOverlay(const BrightnessOverlayConfig& overlay)
{
    _brightnessOverlay = overlay;
    _displayEngine.updateBrightnessOverlay(overlay);
}

void InputController::onEvent(const Event& event)
{
    if (event.id() == AppEvents::SettingsUpdated)
    {
        SettingsResult result;
        if (event.getPayload(result))
        {
            if (result.manualBrightnessPercent)
                _manualPercent = result.manualBrightnessPercent;
            if (_brightnessMode != result.values.brightnessMode ||
                (result.manualBrightnessPercent && _brightnessMode == BrightnessMode::Manual))
            {
                _brightnessMode = result.values.brightnessMode;
                _displayEngine.applyBrightnessMode(_brightnessMode, _manualPercent);
            }
            _applyDisplaySettings();
            _settingsView.receive(result, static_cast<uint64_t>(esp_timer_get_time()) / 1000);
        }
        return;
    }

    ButtonEvent button{};
    if (event.id() != AppEvents::ButtonInput || !event.getPayload(button))
        return;

    const bool startsGesture = button.action == ButtonAction::Pressed;
    const bool activity = startsGesture || (_gestures.tracks(button.id) &&
        (button.action == ButtonAction::LongPress || button.action == ButtonAction::Repeat));
    const bool wokeDisplay = activity && _displayEngine.registerButtonActivity();

    const bool modalActive = _displayEngine.isModalViewActive();
    const bool settingsActive = _displayEngine.isModalViewActive(_settingsView);
    const bool consumePress = button.id == ButtonId::Set && _displayEngine.isOverlayActive();
    const uint64_t generation = (static_cast<uint64_t>(_displayEngine.modalGeneration()) << 32) |
                                _settingsView.editorGeneration();
    if (!_gestures.accepts(button, generation, consumePress, startsGesture && wokeDisplay))
        return;

    switch (inputAction(button, modalActive, settingsActive, _displayEngine.isProvisioningViewActive()))
    {
        case InputAction::AdvanceView:
            _displayEngine.advanceToNextView();
            break;

        case InputAction::OpenSettings:
        case InputAction::ToggleSettings:
            if (_displayEngine.isModalViewActive(_settingsView))
                _displayEngine.dismissModalView();
            else if (!_displayEngine.isModalViewActive())
                _displayEngine.activateModalView(_settingsView, ModalExitBehavior::ResumeSequence);
            break;

        case InputAction::DismissOverlay:
            _displayEngine.dismissOverlay();
            break;

        case InputAction::MoreBrightness:
            adjustBrightness(true);
            break;

        case InputAction::LessBrightness:
            adjustBrightness(false);
            break;

        case InputAction::MenuPrevious:
            interactWithMenu(MenuCommand::Previous, button.action == ButtonAction::Repeat);
            break;
        case InputAction::MenuNext:
            interactWithMenu(MenuCommand::Next, button.action == ButtonAction::Repeat);
            break;
        case InputAction::MenuEnter:
            interactWithMenu(MenuCommand::Enter);
            break;
        case InputAction::MenuHoldEnter:
            interactWithMenu(MenuCommand::HoldEnter);
            break;
        case InputAction::MenuBack:
            interactWithMenu(MenuCommand::Back);
            break;

        case InputAction::CancelProvisioning:
            _displayEngine.cancelProvisioning();
            break;

        case InputAction::TemporaryRestart:
            // Temporary: reboot in place for persistence validation.
            Serial.println("[APP] AUX long press: restarting ESP32");
            Serial.flush();
            ESP.restart();
            break;

        case InputAction::None:
            break;
    }
}

void InputController::interactWithMenu(MenuCommand command, bool repeated)
{
    const uint64_t nowMs = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
    if (_settingsView.interact(command, nowMs, repeated) == MenuResult::Exit)
        _displayEngine.dismissModalView();
}

void InputController::adjustBrightness(bool increase)
{
    const bool manual = _brightnessMode == BrightnessMode::Manual;
    auto& current = manual ? _manualPercent : _automaticCorrectionPercent;
    const auto next = BrightnessAdjustment::adjust(_brightnessMode, current, increase);
    if (current != next)
    {
        if (!_changes.change(manual, next, static_cast<uint64_t>(esp_timer_get_time()) / 1000))
            return;
        current = next;
        if (manual)
            _displayEngine.applyManualBrightness(current);
        else
            _displayEngine.applyAutomaticCorrection(current);
    }

    char percent[5];
    std::snprintf(percent, sizeof(percent), "%u%%", static_cast<unsigned>(current));
    const auto& appearance = _brightnessOverlay.appearance;
    const ContentRun runs[] = {
        {nullptr, appearance.foregroundColor, FontSymbols::Sun},
        {percent, appearance.foregroundColor}
    };
    _displayEngine.showOverlay(runs, 2, appearance, _brightnessOverlay.durationMs);
}
