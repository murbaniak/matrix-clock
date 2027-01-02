#include "InputController.h"

#include <cstdio>
#include <esp_timer.h>
#include "AppEvents.h"
#include "AppTopics.h"
#include "InputAction.h"
#include "SettingsMailbox.h"
#include "../config/BrightnessChanges.h"
#include "../config/ConfigurationManager.h"
#include "../display/BrightnessAdjustment.h"
#include "../display/DisplayEngine.h"
#include "../events/DeliveryContexts.h"
#include "../graphics/FontSymbols.h"
#include "../services/WeatherService.h"
#include "../views/SettingsView.h"

InputController::InputController(DisplayEngine& displayEngine, SettingsView& settingsView,
                                 SettingsMailbox& settingsMailbox, BrightnessChanges& changes,
                                 WeatherService& weatherService, void (*applyDisplaySettings)(),
                                 const ConfigurationManager& configurationManager)
    : _displayEngine(displayEngine), _settingsView(settingsView), _settingsMailbox(settingsMailbox), _changes(changes),
      _weatherService(weatherService), _applyDisplaySettings(applyDisplaySettings),
      _configurationManager(configurationManager)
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

void InputController::setDoublePressEnabled(ButtonId id, bool enabled)
{
    _gestures.setDoublePressEnabled(id, enabled);
}

bool InputController::synchronizeAuxConfig()
{
    if (_auxConfigReady && _configurationManager.matchesAuxGeneration(_auxGeneration))
        return true;

    _gestures.invalidate(ButtonId::Aux);
    _auxConfigReady = _configurationManager.copyAuxConfig(_auxConfig, _auxGeneration);
    setDoublePressEnabled(ButtonId::Aux,
                          _auxConfigReady && _auxConfig.doublePress.action != AuxAction::None);
    return _auxConfigReady;
}

uint64_t InputController::synchronizeGestureContext()
{
    const uint64_t generation = (static_cast<uint64_t>(_displayEngine.modalGeneration()) << 32) |
                                _settingsView.editorGeneration();
    if (_gestureGeneration != generation)
    {
        _gestures.invalidate();
        _gestureGeneration = generation;
    }
    return generation;
}

void InputController::updateGestures(bool cutoffValid, uint32_t cutoffMs)
{
    const uint64_t generation = synchronizeGestureContext();
    if (!cutoffValid)
        return;

    for (uint8_t index = 0; index < ButtonCount; ++index)
    {
        const auto id = static_cast<ButtonId>(index);
        if (id == ButtonId::Aux)
        {
            if (!synchronizeAuxConfig())
                continue;
            if (_settingsMailbox.isSystemBusy())
            {
                _gestures.invalidate(ButtonId::Aux);
                continue;
            }
        }
        dispatchGestures(_gestures.expire(id, cutoffMs, generation), generation);
        if (_gestureGeneration != generation)
            break;
    }
}

void InputController::onEvent(const Event& event)
{
    if (event.id() == AppEvents::SettingsUpdated)
    {
        SettingsResult result;
        if (event.getPayload(result))
        {
            const bool aux = result.producer == SettingsProducer::Aux;
            if (aux)
            {
                if (_auxSettingsTransaction == AuxSettingsTransaction::None || result.id != _auxSettingsRequestId)
                    return;
                // The owner reboots on success. A restart reply only completes the request.
                if (_auxSettingsTransaction == AuxSettingsTransaction::Restart)
                {
                    _auxSettingsTransaction = AuxSettingsTransaction::None;
                    return;
                }
            }

            if (result.manualBrightnessPercent)
                _manualPercent = result.manualBrightnessPercent;
            if (_brightnessMode != result.values.brightnessMode ||
                (result.manualBrightnessPercent && _brightnessMode == BrightnessMode::Manual))
            {
                _brightnessMode = result.values.brightnessMode;
                _displayEngine.applyBrightnessMode(_brightnessMode, _manualPercent);
            }
            _applyDisplaySettings();
            if (aux)
            {
                _settingsView.synchronizeBrightnessMode(result.values.brightnessMode);
                _auxSettingsTransaction = AuxSettingsTransaction::None;
            }
            else
                _settingsView.receive(result, static_cast<uint64_t>(esp_timer_get_time()) / 1000);
        }
    }
}

void InputController::onNotification(const NotificationContext& context)
{
    if (context.topic() != AppTopics::ButtonStateChanged)
        return;
    const auto* payload = context.get<ButtonStateData>();
    if (!payload)
        return;

    const auto& button = *payload;
    const auto index = static_cast<uint8_t>(button.id);
    if (index >= ButtonCount)
        return;

    const uint64_t generation = synchronizeGestureContext();
    auto& press = _physicalPresses[index];
    const bool startsGesture = button.action == ButtonAction::Pressed;
    const bool matchesPress = press.active && press.id == button.pressId;
    const bool activity = startsGesture || (matchesPress &&
        (button.action == ButtonAction::LongPress || button.action == ButtonAction::Repeat));
    if (startsGesture)
        press = {button.pressId, true};
    else if (matchesPress &&
             (button.action == ButtonAction::ShortPress || button.action == ButtonAction::LongPress))
        press.active = false;

    const bool aux = button.id == ButtonId::Aux;
    const bool toggleDisplayOnly = aux && startsGesture && !_displayEngine.isDisplayEnabled();
    const bool wokeDisplay = activity && _displayEngine.registerButtonActivity();

    if (aux)
    {
        if (!synchronizeAuxConfig() || button.auxGeneration != _auxGeneration)
            return;
        if (_settingsMailbox.isSystemBusy())
        {
            _gestures.invalidate(ButtonId::Aux);
            return;
        }
    }

    const bool consumePress = button.id == ButtonId::Set && _displayEngine.isOverlayActive();
    const bool wakeOnly = startsGesture && wokeDisplay && !toggleDisplayOnly;
    dispatchGestures(_gestures.recognize(button, generation, consumePress, wakeOnly, toggleDisplayOnly),
                     generation, &button);
}

void InputController::dispatchGestures(const InputGestures::Result& result, uint64_t generation,
                                       const ButtonStateData* physical)
{
    for (uint8_t index = 0; index < result.count; ++index)
    {
        if (synchronizeGestureContext() != generation)
            return;

        const auto& button = result.events[index];
        const bool immediate = physical && button.action == physical->action &&
            button.pressId == physical->pressId;
        const bool restricted = result.toggleDisplayOnly[index];
        if (immediate || (restricted && !_displayEngine.isDisplayEnabled()) || !_displayEngine.isPresenceBlanked())
            dispatchGesture(button, restricted);
    }
    synchronizeGestureContext();
}

void InputController::dispatchGesture(const ButtonStateData& button, bool toggleDisplayOnly)
{
    if (button.id == ButtonId::Aux)
    {
        if (const auto* assignment = admitAuxAction(button, toggleDisplayOnly))
            dispatchAuxAction(*assignment);
        return;
    }

    const bool modalActive = _displayEngine.isModalViewActive();
    const bool settingsActive = _displayEngine.isModalViewActive(_settingsView);
    const bool temporaryActive = _displayEngine.temporaryViewActive();
    switch (inputAction(button, modalActive, settingsActive,
                        _displayEngine.isProvisioningViewActive(), temporaryActive))
    {
        case InputAction::AdvanceView:
            _displayEngine.advanceToNextView();
            break;

        case InputAction::DismissTemporaryView:
            _displayEngine.dismissTemporaryView();
            break;

        case InputAction::OpenSettings:
        case InputAction::ToggleSettings:
            if (settingsActive)
                _displayEngine.dismissModalView();
            else if (!modalActive || (temporaryActive && _displayEngine.dismissTemporaryView()))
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

        case InputAction::None:
            break;
    }
}

const AuxActionAssignment* InputController::admitAuxAction(const ButtonStateData& button, bool toggleDisplayOnly) const
{
    if (!_auxConfigReady || button.auxGeneration != _auxGeneration ||
        (_displayEngine.isModalViewActive() && !_displayEngine.temporaryViewActive()))
        return nullptr;

    const AuxActionAssignment* assignment;
    switch (button.action)
    {
        case ButtonAction::ShortPress: assignment = &_auxConfig.shortPress; break;
        case ButtonAction::LongPress: assignment = &_auxConfig.longPress; break;
        case ButtonAction::DoublePress: assignment = &_auxConfig.doublePress; break;
        default: return nullptr;
    }
    if (assignment->action == AuxAction::None)
        return nullptr;
    if ((toggleDisplayOnly || !_displayEngine.isDisplayEnabled()) && assignment->action != AuxAction::ToggleDisplay)
        return nullptr;
    if (_settingsMailbox.isSystemBusy())
        return nullptr;

    return _configurationManager.matchesAuxGeneration(button.auxGeneration) ? assignment : nullptr;
}

void InputController::dispatchAuxAction(const AuxActionAssignment& assignment)
{
    switch (assignment.action)
    {
        case AuxAction::NextView:
        case AuxAction::PreviousView:
            if (_displayEngine.temporaryViewActive() && !_displayEngine.dismissTemporaryView())
                break;
            if (assignment.action == AuxAction::NextView)
                _displayEngine.advanceToNextView();
            else
                _displayEngine.advanceToPreviousView();
            break;
        case AuxAction::SelectView:
            _displayEngine.activateTemporaryView(assignment.viewId);
            break;
        case AuxAction::ToggleDisplay:
            _displayEngine.toggleDisplay();
            break;
        case AuxAction::ToggleAutomaticCycling:
            _displayEngine.toggleAutomaticCycling();
            break;
        case AuxAction::ToggleBrightnessMode:
            toggleBrightnessMode();
            break;
        case AuxAction::IncreaseBrightness:
            adjustBrightness(true);
            break;
        case AuxAction::DecreaseBrightness:
            adjustBrightness(false);
            break;
        case AuxAction::ToggleBackgroundEffects:
            _displayEngine.toggleBackgroundEffects();
            break;
        case AuxAction::RefreshWeather:
            _weatherService.requestRefresh();
            break;
        case AuxAction::Restart:
            requestRestart();
            break;
        case AuxAction::LedMatrixTest:
            if (_displayEngine.ledMatrixTestState().active())
                _displayEngine.stopLedMatrixTest();
            else
                _displayEngine.startLedMatrixTest(LedMatrixTestPattern::Full);
            break;
        case AuxAction::None:
        default:
            break;
    }
}

void InputController::interactWithMenu(MenuCommand command, bool repeated)
{
    const uint64_t nowMs = static_cast<uint64_t>(esp_timer_get_time()) / 1000;
    if (_settingsView.interact(command, nowMs, repeated) == MenuResult::Exit)
        _displayEngine.dismissModalView();
}

bool InputController::toggleBrightnessMode()
{
    const auto next = _brightnessMode == BrightnessMode::Manual ? BrightnessMode::Automatic : BrightnessMode::Manual;
    return submitAuxSettingsRequest({
        0,
        {SettingProperty::BrightnessMode, ChoiceValue{static_cast<uint8_t>(_brightnessMode)},
         ChoiceValue{static_cast<uint8_t>(next)}}
    });
}

bool InputController::requestRestart()
{
    return submitAuxSettingsRequest({0, {}, SystemOperation::Restart});
}

bool InputController::submitAuxSettingsRequest(SettingsRequest request)
{
    if (_auxSettingsTransaction != AuxSettingsTransaction::None)
        return false;

    request.id = _auxSettingsRequestId + 1;
    if (request.id == 0)
        request.id = 1;
    request.producer = SettingsProducer::Aux;
    if (!_settingsMailbox.submit(request))
        return false;

    _auxSettingsRequestId = request.id;
    _auxSettingsTransaction = request.operation == SystemOperation::Restart ?
        AuxSettingsTransaction::Restart : AuxSettingsTransaction::BrightnessMode;
    return true;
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
