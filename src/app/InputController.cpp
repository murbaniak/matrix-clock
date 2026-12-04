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
                                 BrightnessChanges& changes)
    : _displayEngine(displayEngine), _settingsView(settingsView), _changes(changes)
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

void InputController::onEvent(const Event& event)
{
    ButtonEvent button{};
    if (event.id() != AppEvents::ButtonInput || !event.getPayload(button))
        return;

    const bool modalActive = _displayEngine.isModalViewActive();
    const bool settingsActive = _displayEngine.isModalViewActive(_settingsView);
    const bool consumePress = button.id == ButtonId::Set && _displayEngine.isOverlayActive();
    if (!_gestures.accepts(button, _displayEngine.modalGeneration(), consumePress))
        return;

    switch (inputAction(button, modalActive, settingsActive))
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
            interactWithMenu(MenuCommand::Previous);
            break;
        case InputAction::MenuNext:
            interactWithMenu(MenuCommand::Next);
            break;
        case InputAction::MenuEnter:
            interactWithMenu(MenuCommand::Enter);
            break;
        case InputAction::MenuBack:
            interactWithMenu(MenuCommand::Back);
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

void InputController::interactWithMenu(MenuCommand command)
{
    const uint64_t nowMs = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
    if (_settingsView.interact(command, nowMs) == MenuResult::Exit)
        _displayEngine.dismissModalView();
}

void InputController::adjustBrightness(bool increase)
{
    const bool manual = _brightnessMode == BrightnessMode::Manual;
    auto& current = manual ? _manualPercent : _automaticCorrectionPercent;
    const auto next = BrightnessAdjustment::adjust(_brightnessMode, current, increase);
    if (current != next)
    {
        current = next;
        if (manual)
            _displayEngine.applyManualBrightness(current);
        else
            _displayEngine.applyAutomaticCorrection(current);
        _changes.change(manual, current, static_cast<uint64_t>(esp_timer_get_time()) / 1000);
    }

    char percent[5];
    std::snprintf(percent, sizeof(percent), "%u%%", static_cast<unsigned>(current));
    const auto& appearance = _brightnessOverlay.appearance;
    const ContentRun runs[] = {
        {nullptr, appearance.foregroundColor, manual ? FontSymbols::Sun : static_cast<uint32_t>('A')},
        {percent, appearance.foregroundColor}
    };
    _displayEngine.showOverlay(runs, 2, appearance, _brightnessOverlay.durationMs);
}
