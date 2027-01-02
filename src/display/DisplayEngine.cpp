#include "BackgroundRenderer.h"
#include "DisplayEngine.h"
#include "../config/BrightnessOverlayConfig.h"
#include "BrightnessAdjustment.h"
#include "../config/ViewsConfig.h"
#include "../core/FlashWriteCoordinator.h"
#include "../diagnostics/PowerOnSelfTest.h"
#include "../app/AppEvents.h"
#include "../app/AppTopics.h"
#include "../app/InputController.h"
#include "../events/DeliveryContexts.h"
#include "../services/ButtonService.h"
#include "../services/RestDevelopmentServer.h"
#include "../views/ProvisioningView.h"

#include <Arduino.h>
#include <algorithm>
#include <cmath>
#include <esp_timer.h>

namespace
{
    constexpr uint32_t TargetFps = 30;
    constexpr int64_t TransmissionSettleUs = 1000;
#if MATRIX_FLASH_RESUME_HOLDOFF_MS > 0
    constexpr uint64_t FlashResumeHoldoffUs = uint64_t{MATRIX_FLASH_RESUME_HOLDOFF_MS} * 1000;
#endif
    constexpr uint32_t TemporaryStaticDurationMs = 5000;
    constexpr size_t SequenceSlotCount = DisplaySequence::MaxEntries + NormalViewCount;

    constexpr uint32_t LedMatrixTestTimeoutMs = 120000;
    constexpr uint32_t HorizontalBarStepMs = 200;
    constexpr uint32_t VerticalBarStepMs = 100;
    constexpr uint32_t SerpentineChaseStepMs = 50;
    constexpr uint32_t BrightnessRampMs = 5000;
    // Indexed from Red through Off, in full-sequence order.
    constexpr uint32_t LedMatrixTestDurationsMs[] = {
        2000, 2000, 2000, 2000, 2000, 2000,
        HorizontalBarStepMs * FrameBuffer::Height,
        VerticalBarStepMs * FrameBuffer::Width,
        SerpentineChaseStepMs * FrameBuffer::PixelCount,
        BrightnessRampMs, 2000
    };
    constexpr auto FirstTestPattern = static_cast<uint8_t>(LedMatrixTestPattern::Red);
    constexpr auto LastTestPattern = static_cast<uint8_t>(LedMatrixTestPattern::Off);
    static_assert(sizeof(LedMatrixTestDurationsMs) / sizeof(LedMatrixTestDurationsMs[0]) ==
                  LastTestPattern - FirstTestPattern + 1);

    constexpr uint32_t TaskStackBytes = 4096;

    constexpr UBaseType_t TaskPriority = 2;

    constexpr BaseType_t TaskCore = 1;
}

// --------------------------------------------------
// Construction
// --------------------------------------------------

DisplayEngine::DisplayEngine(
    FrameBuffer& frameBuffer,
    Graphics& graphics,
    LedMatrixDriver& driver,
    FlashWriteCoordinator& flashWriteCoordinator,
    EventDispatcher& eventDispatcher,
    EventScheduler& eventScheduler,
    const ViewRegistry& viewRegistry,
    DisplaySequence& displaySequence
)
    : _frameBuffer(frameBuffer),
      _graphics(graphics),
      _driver(driver),
      _flashWriteCoordinator(flashWriteCoordinator),
      _eventDispatcher(eventDispatcher),
      _eventScheduler(eventScheduler),
      _viewRegistry(viewRegistry),
      _displaySequence(displaySequence),
      _brightnessController(
          BoardConfig::LED_DEFAULT_BRIGHTNESS),
      _targetBrightness(
          BoardConfig::LED_DEFAULT_BRIGHTNESS),
      _previousBrightness(
          BoardConfig::LED_DEFAULT_BRIGHTNESS)
{
    _driver.setDisplayStatisticsTargetFps(TargetFps);
}

// --------------------------------------------------
// Task startup
// --------------------------------------------------

bool DisplayEngine::begin()
{
    if (_taskHandle != nullptr)
    {
        return false;
    }

    if (_manualViewTimeoutMs == 0 || !_displaySequence.isValid())
    {
        Serial.println(
            "[DISPLAY] Invalid display sequence"
        );

        return false;
    }

    if (!_viewRegistry.firstAvailableView())
        return false;

    _previousFrameValid = false;
    _lastTransmissionMs = 0;

    const BaseType_t result =
        xTaskCreatePinnedToCore(
            taskEntry,
            "DisplayEngine",
            TaskStackBytes,
            this,
            TaskPriority,
            &_taskHandle,
            TaskCore
        );

    if (result != pdPASS)
    {
        _taskHandle = nullptr;

        Serial.println(
            "[DISPLAY] Failed to create task"
        );

        return false;
    }

    return true;
}

// --------------------------------------------------
// FreeRTOS task entry point
// --------------------------------------------------

void DisplayEngine::taskEntry(
    void* parameter
)
{
    auto* engine =
        static_cast<DisplayEngine*>(parameter);

    engine->run();

    vTaskDelete(nullptr);
}

// --------------------------------------------------
// Monotonic time
// --------------------------------------------------

uint64_t DisplayEngine::monotonicMs()
{
    return static_cast<uint64_t>(
        esp_timer_get_time()
    ) / 1000ULL;
}

// --------------------------------------------------
// View activation
// --------------------------------------------------

void DisplayEngine::activateView(
    size_t index,
    uint64_t nowMs
)
{
    const DisplaySequenceEntry* entry =
        _displaySequence.getEntry(index);

    if (entry == nullptr ||
        entry->view == nullptr || entry->view->mode() == ViewMode::Off)
    {
        Serial.println(
            "[DISPLAY] Invalid sequence entry"
        );

        return;
    }

    _activeSequenceIndex = index;
    _viewStartMs = nowMs;

    entry->view->activateBackground(_ledMatrixTest.active() ? nowMs : monotonicMs());
    entry->view->onEnter(nowMs);

    Serial.printf(
        "[DISPLAY] Sequence: %u/%u, "
        "view: %s, duration: %lu ms\r\n",

        static_cast<unsigned>(
            _activeSequenceIndex + 1
        ),

        static_cast<unsigned>(
            _displaySequence.count()
        ),

        entry->view->name(),

        static_cast<unsigned long>(
            entry->durationMs
        )
    );
}

// --------------------------------------------------
// Modal view management
// --------------------------------------------------

bool DisplayEngine::isDisplayTaskContext() const
{
    return _taskHandle != nullptr &&
           xTaskGetCurrentTaskHandle() == _taskHandle;
}

bool DisplayEngine::isModalViewActive() const
{
    return _mode == DisplayMode::Modal;
}

bool DisplayEngine::isModalViewActive(const View& view) const
{
    return isModalViewActive() && _modalView == &view;
}

bool DisplayEngine::isProvisioningViewActive() const
{
    return _provisioningView && isModalViewActive(*_provisioningView);
}

void DisplayEngine::cancelProvisioning()
{
    if (isProvisioningViewActive())
        _provisioningView->cancel();
}

void DisplayEngine::updateProvisioningView()
{
    if (!_provisioningView)
        return;
    const bool visible = _provisioningView->visible();
    if (visible == isProvisioningViewActive())
        return;
    if (isModalViewActive())
        dismissModalView();
    if (visible)
        activateModalView(*_provisioningView, ModalExitBehavior::ResumeSequence);
}

View* DisplayEngine::getActiveView() const
{
    if (_mode == DisplayMode::Modal)
    {
        return _modalView;
    }

    return getUnderlyingView();
}

View* DisplayEngine::getUnderlyingView() const
{
    const DisplaySequenceEntry* entry =
        _displaySequence.getEntry(
            _activeSequenceIndex
        );

    return entry != nullptr
        ? entry->view
        : nullptr;
}

bool DisplayEngine::temporaryViewActive() const
{
    return isModalViewActive() && _temporaryModal;
}

bool DisplayEngine::activateTemporaryView(const char* id)
{
    if (!isDisplayTaskContext() || !id || normalViewIndex(id) == NormalViewCount)
        return false;

    const bool replacing = temporaryViewActive();
    if (isModalViewActive() && !replacing)
        return false;

    View* target = _viewRegistry.findView(id);
    if (!target)
        return false;
    if (replacing && target == _modalView)
        return true;
    if (target == (replacing ? _temporaryUnderlyingView : getUnderlyingView()))
        return !replacing || dismissTemporaryView();

    const uint64_t nowMs = _ledMatrixTest.active() ? _ledMatrixTestStartedMs : monotonicMs();
    if (replacing)
        exitModalTarget(nowMs);
    else
    {
        resumeNormalAfterPause(_overlay.dismiss(nowMs));
        _temporaryUnderlyingView = getUnderlyingView();
        _suspendedMode = _mode;
        _modalExit = ModalExitBehavior::ResumeSequence;
        // Include any blank interval already owed to the underlying view.
        _modalStartedMs = _displayBlanked ? _displayBlankedAt : nowMs;
    }
    // The new target owns only the remainder of an ongoing blank interval.
    if (_displayBlanked)
        _displayBlankedAt = nowMs;

    _mode = DisplayMode::Modal;
    _temporaryModal = true;
    _modalView = target;
    _temporaryStatus = PresentationStatus::Unevaluated;
    _temporaryStatusStartedMs = nowMs;
    ++_modalGeneration;
    target->setCompletionPolicy(HorizontalScroller::CompletionPolicy::Temporary);
    target->activateBackground(nowMs);
    target->onEnter(nowMs);
    return true;
}

bool DisplayEngine::dismissTemporaryView()
{
    return isDisplayTaskContext() && temporaryViewActive() && dismissModalView();
}

void DisplayEngine::exitModalTarget(uint64_t nowMs)
{
    _modalView->onExit(nowMs);
    if (_temporaryModal)
        _modalView->setCompletionPolicy(HorizontalScroller::CompletionPolicy::Existing);
}

void DisplayEngine::updateTemporaryCompletion(uint64_t nowMs)
{
    if (!temporaryViewActive() || _displayBlanked)
        return;

    const auto status = _modalView->presentationStatus();
    if (status != _temporaryStatus)
    {
        _temporaryStatus = status;
        _temporaryStatusStartedMs = nowMs;
    }

    if ((status == PresentationStatus::Static &&
         nowMs - _temporaryStatusStartedMs >= TemporaryStaticDurationMs) ||
        (status == PresentationStatus::Scrolling && _modalView->presentationComplete()))
        dismissTemporaryView();
}

bool DisplayEngine::activateModalView(
    const char* viewId
)
{
    if (!isDisplayTaskContext())
    {
        Serial.println(
            "[DISPLAY] Modal activation rejected: "
            "invalid task context"
        );

        return false;
    }

    View* view =
        _viewRegistry.findView(viewId);

    if (!view || view->mode() == ViewMode::Off)
    {
        Serial.println(
            "[DISPLAY] Modal activation rejected: "
            "unknown view"
        );

        return false;
    }

    return activateModalView(*view);
}

bool DisplayEngine::activateModalView(View& view, ModalExitBehavior exit)
{
    if (!isDisplayTaskContext() || view.mode() == ViewMode::Off)
        return false;

    // Nested modal views are not supported.

    if (_mode == DisplayMode::Modal)
    {
        if (!temporaryViewActive() && _modalView == &view)
        {
            // Already active. Nothing to do.

            return true;
        }

        Serial.println(
            "[DISPLAY] Modal activation rejected: "
            "another modal view is active"
        );

        return false;
    }

    const uint64_t nowMs =
        monotonicMs();

    // End the normal view's blank interval before handing visibility to the legacy modal.
    finishLedMatrixTest(nowMs);
    resumeDisplayBlanking(nowMs);
    resumeNormalAfterPause(_overlay.dismiss(nowMs));

    if (exit == ModalExitBehavior::RestartSequence)
    {
        if (View* current = getActiveView())
            current->onExit(nowMs);
    }

    _suspendedMode = _mode;
    _modalExit = exit;
    _modalStartedMs = nowMs;
    ++_modalGeneration;
    _modalView = &view;
    _mode = DisplayMode::Modal;

    _modalView->onEnter(nowMs);

    Serial.printf(
        "[DISPLAY] Modal activated: %s\r\n",
        _modalView->name()
    );

    return true;
}

bool DisplayEngine::dismissModalView()
{
    if (!isDisplayTaskContext())
    {
        Serial.println(
            "[DISPLAY] Modal dismissal rejected: "
            "invalid task context"
        );

        return false;
    }

    if (_mode != DisplayMode::Modal ||
        _modalView == nullptr ||
        (isProvisioningViewActive() && _provisioningView->visible()))
    {
        return false;
    }

    const uint64_t nowMs = _ledMatrixTest.active() ? _ledMatrixTestStartedMs : monotonicMs();
    exitModalTarget(nowMs);

    Serial.printf(
        "[DISPLAY] Modal dismissed: %s\r\n",
        _modalView->name()
    );

    const bool temporary = temporaryViewActive();
    _modalView = nullptr;
    _temporaryModal = false;
    ++_modalGeneration;
    if (temporary)
        restoreTemporaryUnderlying(nowMs);
    else if (_modalExit == ModalExitBehavior::ResumeSequence)
    {
        _mode = _suspendedMode;
        const uint64_t pausedMs = nowMs - _modalStartedMs;
        resumeNormalAfterPause(pausedMs);
        reconcileAvailability(nowMs);
    }
    else
    {
        _mode = DisplayMode::Sequence;
        startAvailableView(nowMs);
    }
    applyPendingAutomaticCycling(nowMs);

    return true;
}

void DisplayEngine::restoreTemporaryUnderlying(uint64_t nowMs)
{
    _mode = _suspendedMode;
    View* underlying = _temporaryUnderlyingView;
    _temporaryUnderlyingView = nullptr;
    // The suspension accounts through dismissal; normal blanking owns the rest.
    if (_displayBlanked)
        _displayBlankedAt = nowMs;

    if (underlying && getUnderlyingView() == underlying && underlying->mode() != ViewMode::Off)
    {
        resumeNormalAfterPause(nowMs - _modalStartedMs);
        return;
    }

    if (underlying)
        underlying->onExit(nowMs);
    _activeSequenceIndex = SequenceSlotCount;
    startAvailableView(nowMs);
}

// --------------------------------------------------
// Automatic view cycling
// --------------------------------------------------

bool DisplayEngine::toggleAutomaticCycling()
{
    if (!isDisplayTaskContext() || (isModalViewActive() && !temporaryViewActive()))
        return false;

    _automaticCyclingEnabled = !_automaticCyclingEnabled;
    _automaticCyclingPending = _automaticCyclingEnabled;
    if (!_automaticCyclingEnabled || isModalViewActive())
        return true;

    applyPendingAutomaticCycling(normalPresentationTime());
    return true;
}

void DisplayEngine::applyPendingAutomaticCycling(uint64_t nowMs)
{
    if (!_automaticCyclingPending || isModalViewActive())
        return;

    size_t index = 0;
    if (!_displaySequence.findNextAvailableEntry(_activeSequenceIndex, SequenceSelection::Automatic, index))
        return;

    _automaticCyclingPending = false;
    _mode = DisplayMode::Sequence;
    selectSequenceEntry(index, nowMs);
}

void DisplayEngine::updateActiveView(
    uint64_t nowMs
)
{
    // Suspend automatic cycling in modal mode.

    if (_mode == DisplayMode::Modal || _overlay.active())
    {
        return;
    }

    reconcileAvailability(nowMs);
    if (!_automaticCyclingEnabled || _automaticCyclingPending)
        return;

    const auto* current = _displaySequence.getEntry(_activeSequenceIndex);
    if (!current || !current->view)
        return;

    const uint64_t elapsed = nowMs - _viewStartMs;
    size_t nextIndex = 0;

    if (_mode == DisplayMode::Manual)
    {
        if (current->view->durationElapsed(elapsed, _manualViewTimeoutMs) &&
            _displaySequence.findNextAvailableEntry(0, SequenceSelection::Automatic, nextIndex))
        {
            _mode = DisplayMode::Sequence;
            selectSequenceEntry(nextIndex, nowMs);
        }
        return;
    }

    if ((current->view->mode() != ViewMode::Auto || !current->durationMs ||
         current->view->durationElapsed(elapsed, current->durationMs)) &&
        _displaySequence.findNextAvailableEntry(
            _activeSequenceIndex + 1, SequenceSelection::Automatic, nextIndex) &&
        nextIndex != _activeSequenceIndex)
    {
        selectSequenceEntry(nextIndex, nowMs);
    }
}

bool DisplayEngine::configureManualViewTimeout(uint32_t timeoutMs)
{
    if ((_taskHandle && !isDisplayTaskContext()) || timeoutMs == 0)
        return false;

    _manualViewTimeoutMs = timeoutMs;
    return true;
}

bool DisplayEngine::advanceToNextView(bool requireUnobstructed)
{
    return advanceManualView(SequenceDirection::Forward, requireUnobstructed);
}

bool DisplayEngine::advanceToPreviousView(bool requireUnobstructed)
{
    return advanceManualView(SequenceDirection::Backward, requireUnobstructed);
}

bool DisplayEngine::advanceManualView(SequenceDirection direction, bool requireUnobstructed)
{
    if (!isDisplayTaskContext() || isModalViewActive() || _displayBlanked || _displayDisabled ||
        (requireUnobstructed && _overlay.active()))
        return false;

    dismissOverlay();
    const View* current = getActiveView();
    size_t startIndex = _activeSequenceIndex + 1;
    if (direction == SequenceDirection::Backward)
        startIndex = current && _activeSequenceIndex > 0 ? _activeSequenceIndex - 1 : SequenceSlotCount - 1;

    size_t nextIndex = 0;
    if (_displaySequence.findAvailableEntry(startIndex, SequenceSelection::Manual, direction,
                                            nextIndex, requireUnobstructed ? current : nullptr))
    {
        _mode = DisplayMode::Manual;
        selectSequenceEntry(nextIndex, _ledMatrixTest.active() ? _ledMatrixTestStartedMs : monotonicMs());
        return true;
    }
    return false;
}

void DisplayEngine::setViewAvailability(const ViewModes& modes, uint8_t appendedViews)
{
    if (_taskHandle && !isDisplayTaskContext())
        return;

    for (uint8_t appendedView = 0; appendedView < NormalViewCount; ++appendedView)
    {
        if (!(appendedViews & (1U << appendedView)))
            continue;
        const auto* active = _displaySequence.getEntry(_activeSequenceIndex);
        const bool moveActive = _activeSequenceIndex == DisplaySequence::MaxEntries + appendedView &&
                                active && active->view;
        const size_t newIndex = _displaySequence.count();
        if (_displaySequence.addEntry(NormalViewIds[appendedView],
                                      DisplaySequenceConfig::DefaultDurationsMs[appendedView]) && moveActive)
            _activeSequenceIndex = newIndex;
    }

    for (size_t i = 0; i < NormalViewCount; ++i)
        if (View* view = _viewRegistry.findView(NormalViewIds[i]))
            view->setMode(modes[i]);
    _displaySequence.refreshManualFallbacks();
}

uint64_t DisplayEngine::normalPresentationTime() const
{
    if (_mode == DisplayMode::Modal)
        return _modalStartedMs;
    if (_ledMatrixTest.active())
        return _ledMatrixTestStartedMs;
    if (_overlay.active())
        return _overlay.startedAt();
    return _displayBlanked ? _displayBlankedAt : monotonicMs();
}

uint64_t DisplayEngine::configurationPresentationTime(const View& view, uint64_t normalTime) const
{
    if (temporaryViewActive() && _modalView == &view)
    {
        if (_ledMatrixTest.active())
            return _ledMatrixTestStartedMs;
        return _displayBlanked ? _displayBlankedAt : monotonicMs();
    }
    return normalTime;
}

void DisplayEngine::replaceSequence(const DisplaySequenceConfig& sequence, const ViewModes& modes)
{
    if (!isDisplayTaskContext())
        return;

    // Compare before changing eligibility so an unrelated PATCH cannot
    // disturb the current dwell, including temporary or suspended views.
    bool changed = _displaySequence.count() != sequence.entryCount;
    for (size_t i = 0; !changed && i < sequence.entryCount; ++i)
    {
        const auto* entry = _displaySequence.getEntry(i);
        changed = entry->view != _viewRegistry.findView(sequence.entries[i].id) ||
                  entry->durationMs != sequence.entries[i].durationMs;
    }
    for (size_t i = 0; !changed && i < NormalViewCount; ++i)
        changed = _viewRegistry.findView(NormalViewIds[i])->mode() != modes[i];
    if (!changed)
        return;

    const auto* old = _displaySequence.getEntry(_activeSequenceIndex);
    auto* previous = old ? old->view : nullptr;
    setViewAvailability(modes);
    auto& normalMode = _mode == DisplayMode::Modal ? _suspendedMode : _mode;
    const auto selection = normalMode == DisplayMode::Manual || _automaticCyclingPending ?
        SequenceSelection::Manual : SequenceSelection::Automatic;
    size_t next = 0;
    if (_displaySequence.replace(sequence, _activeSequenceIndex, selection, next))
    {
        _activeSequenceIndex = next;
        applyPendingAutomaticCycling(normalPresentationTime());
        return;
    }

    if (temporaryViewActive())
    {
        // Sequence mode can be displaying a Manual fallback when no Auto entry is eligible.
        auto restorationSelection = selection;
        if (selection == SequenceSelection::Automatic && _temporaryUnderlyingView &&
            _temporaryUnderlyingView->mode() == ViewMode::Manual &&
            !_displaySequence.findNextAvailableEntry(0, SequenceSelection::Automatic, next))
            restorationSelection = SequenceSelection::Manual;

        // Track the suspended instance even if its original occurrence was removed.
        _activeSequenceIndex = SequenceSlotCount;
        for (size_t index = 0; _temporaryUnderlyingView && index < SequenceSlotCount; ++index)
        {
            const auto* entry = _displaySequence.getEntry(index);
            if (entry && entry->view == _temporaryUnderlyingView &&
                _displaySequence.findNextAvailableEntry(index, restorationSelection, next) && next == index)
            {
                _activeSequenceIndex = index;
                break;
            }
        }
        return;
    }

    const auto replacementSelection = _automaticCyclingPending ? SequenceSelection::Automatic : selection;
    if (!_displaySequence.findNextAvailableEntry(_activeSequenceIndex, replacementSelection, next))
        _displaySequence.findNextAvailableEntry(_activeSequenceIndex, SequenceSelection::Manual, next);

    if (_mode == DisplayMode::Modal && _modalExit == ModalExitBehavior::RestartSequence)
    {
        _activeSequenceIndex = next;
        return;
    }
    const auto nowMs = normalPresentationTime();
    if (previous)
        previous->onExit(nowMs);
    activateView(next, nowMs);
    applyPendingAutomaticCycling(nowMs);
}

void DisplayEngine::startAvailableView(uint64_t nowMs)
{
    size_t index = 0;
    _mode = DisplayMode::Sequence;
    if (_displaySequence.findNextAvailableEntry(0, SequenceSelection::Automatic, index) ||
        _displaySequence.findNextAvailableEntry(0, SequenceSelection::Manual, index))
        activateView(index, nowMs);
}

void DisplayEngine::reconcileAvailability(uint64_t nowMs)
{
    if (temporaryViewActive())
        return;

    auto* current = getActiveView();
    if (current && current->mode() != ViewMode::Off)
        return;

    if (current)
        current->onExit(nowMs);
    startAvailableView(nowMs);
}

void DisplayEngine::selectSequenceEntry(size_t index, uint64_t nowMs)
{
    if (index == _activeSequenceIndex)
    {
        _viewStartMs = nowMs;
        return;
    }

    if (View* current = getActiveView())
        current->onExit(nowMs);

    activateView(index, nowMs);
}

// --------------------------------------------------
// Frame change detection
// --------------------------------------------------

bool DisplayEngine::frameChanged() const
{
    if (!_previousFrameValid ||
        _driver.getBrightness() != _previousBrightness)
    {
        return true;
    }

    const MatrixColor* pixels =
        _frameBuffer.data();

    for (uint16_t i = 0;
         i < FrameBuffer::PixelCount;
         ++i)
    {
        if (pixels[i] != _previousFrame[i])
        {
            return true;
        }
    }

    return false;
}

void DisplayEngine::saveFrame(bool blankOutput)
{
    const MatrixColor* pixels =
        _frameBuffer.data();

    for (uint16_t i = 0;
         i < FrameBuffer::PixelCount;
         ++i)
    {
        _previousFrame[i] = blankOutput ? MatrixColors::Black : pixels[i];
    }

    _previousBrightness =
        _driver.getBrightness();

    _previousFrameValid = true;
}

// --------------------------------------------------
// Brightness control
// --------------------------------------------------

void DisplayEngine::configureGammaCorrection(uint8_t gammaTenths)
{
    if (gammaTenths < 10 || gammaTenths > 30 || gammaTenths == _gammaTenths)
        return;

    _gammaTenths = gammaTenths;
    if (_gammaTenths == 10)
        return;

    const double gamma = _gammaTenths / 10.0;
    _gammaTable[0] = 0;
    for (uint16_t level = 1; level < 255; ++level)
    {
        const long mapped = std::lround(255.0 * std::pow(level / 255.0, gamma));
        _gammaTable[level] = static_cast<uint8_t>(std::max(1L, mapped));
    }
    _gammaTable[255] = 255;
}

uint8_t DisplayEngine::mapBrightness(uint8_t brightness) const
{
    return _gammaTenths == 10 ? brightness : _gammaTable[brightness];
}

void DisplayEngine::applyManualBrightness(uint8_t percent)
{
    if (!isDisplayTaskContext())
        return;
    const auto level = BrightnessAdjustment::manualLevel(percent);
    _targetBrightness.store(level, std::memory_order_relaxed);
    _brightnessController.setImmediate(level);
}

void DisplayEngine::applyBrightnessMode(BrightnessMode mode, uint8_t manualPercent)
{
    if (!isDisplayTaskContext())
        return;

    _brightnessMode = mode;
    if (mode == BrightnessMode::Manual)
        applyManualBrightness(manualPercent);
    else
        _automaticBrightness.acceptCurrentCandidate();
}

void DisplayEngine::applyAutomaticCorrection(uint8_t percent)
{
    if (isDisplayTaskContext())
        _automaticBrightness.setCorrection(percent);
}

void DisplayEngine::onNotification(const NotificationContext& context)
{
    if (context.topic() == AppTopics::PresenceChanged)
    {
        if (const auto* sample = context.get<PresenceData>())
        {
            const auto now = monotonicMs();
            const auto sampleNow = MeasurementFreshness::sampleReadTime(sample->monotonicMs, now);
            _presence.observe(MeasurementFreshness::evaluatePresence(
                *sample, _measurementFreshness.policy().presence, sampleNow), sampleNow);
        }
        return;
    }
    if (context.topic() != AppTopics::AmbientLightChanged)
        return;
    const auto* sample = context.get<AmbientLightData>();
    if (!sample || !MeasurementFreshness::admitAmbient(*sample, _automaticBrightness.latest()))
        return;

    const auto now = monotonicMs();
    _automaticBrightness.observe(MeasurementFreshness::evaluateAmbient(
        *sample, _measurementFreshness.policy().ambient, now), now);
}

void DisplayEngine::configurePresence(const PresenceConfig& config)
{
    if (!_taskHandle)
    {
        _presence.configure(config);
        return;
    }
    portENTER_CRITICAL(&_brightnessPolicyLock);
    _pendingPresencePolicy = config;
    _presencePolicyReady = true;
    portEXIT_CRITICAL(&_brightnessPolicyLock);
}

void DisplayEngine::configureMeasurementFreshness(const MeasurementFreshness::Policy& policy)
{
    if (!_taskHandle)
    {
        _measurementFreshness.configure(policy);
        return;
    }
    portENTER_CRITICAL(&_brightnessPolicyLock);
    _pendingMeasurementPolicy = policy;
    _measurementPolicyReady = true;
    portEXIT_CRITICAL(&_brightnessPolicyLock);
}

void DisplayEngine::submitBrightnessPolicy(const BrightnessConfig& config, uint32_t staleTimeoutMs)
{
    portENTER_CRITICAL(&_brightnessPolicyLock);
    _pendingBrightnessPolicy = config;
    _pendingStaleTimeoutMs = staleTimeoutMs;
    _brightnessPolicyReady = true;
    portEXIT_CRITICAL(&_brightnessPolicyLock);
}

void DisplayEngine::showOverlay(const ContentRun* runs, size_t count,
                                const ViewAppearanceConfig& appearance, uint32_t durationMs)
{
    if (!isDisplayTaskContext() || isModalViewActive() || _displayDisabled || _ledMatrixTest.active())
        return;
    const auto nowMs = monotonicMs();
    if (_overlay.show(_graphics, runs, count, appearance, durationMs, nowMs))
        resumeDisplayBlanking(nowMs);
}

void DisplayEngine::updateBrightnessOverlay(const BrightnessOverlayConfig& config)
{
    if (isDisplayTaskContext())
        _overlay.updateBrightness(_graphics, config, monotonicMs());
}

void DisplayEngine::dismissOverlay()
{
    if (isDisplayTaskContext())
        resumeNormalAfterPause(_overlay.dismiss(monotonicMs()));
}

bool DisplayEngine::toggleDisplay()
{
    if (!isDisplayTaskContext())
        return false;

    _displayDisabled = !_displayDisabled;
    if (_displayDisabled)
    {
        if (_ledMatrixTest.active())
            finishLedMatrixTest(monotonicMs());
        dismissOverlay();
    }
    return true;
}

bool DisplayEngine::startLedMatrixTest(LedMatrixTestPattern selection)
{
    if (!isDisplayTaskContext() || _ledMatrixTest.active() ||
        selection == LedMatrixTestPattern::None || selection > LedMatrixTestPattern::Off ||
        _displayDisabled || (isModalViewActive() && !temporaryViewActive()))
        return false;

    const auto nowMs = monotonicMs();
    // Close existing pauses before freezing presentation time for the test.
    resumeDisplayBlanking(nowMs);
    resumeNormalAfterPause(_overlay.dismiss(nowMs));
    _ledMatrixTestStartedMs = nowMs;
    _ledMatrixTest = {selection, LedMatrixTestPattern::None};
    _previousFrameValid = false;
    return true;
}

bool DisplayEngine::stopLedMatrixTest()
{
    if (!isDisplayTaskContext())
        return false;
    if (_ledMatrixTest.active())
        finishLedMatrixTest(monotonicMs());
    return true;
}

LedMatrixTestState DisplayEngine::ledMatrixTestState() const
{
    return isDisplayTaskContext() ? _ledMatrixTest : LedMatrixTestState{};
}

void DisplayEngine::finishLedMatrixTest(uint64_t nowMs)
{
    if (!_ledMatrixTest.active())
        return;

    const auto pausedMs = nowMs - _ledMatrixTestStartedMs;
    if (temporaryViewActive())
    {
        // The underlying view remains suspended until the temporary view exits.
        _temporaryStatusStartedMs += pausedMs;
        _modalView->resumeAfterPause(pausedMs);
    }
    else
        resumeNormalAfterPause(pausedMs);

    _ledMatrixTest = {};
    _previousFrameValid = false;
}

void DisplayEngine::updateLedMatrixTest(uint64_t nowMs, uint32_t& patternElapsedMs)
{
    if (!_ledMatrixTest.active())
        return;

    const auto elapsedMs = nowMs - _ledMatrixTestStartedMs;
    if (elapsedMs >= LedMatrixTestTimeoutMs)
    {
        finishLedMatrixTest(nowMs);
        return;
    }

    patternElapsedMs = static_cast<uint32_t>(elapsedMs);
    if (_ledMatrixTest.selected != LedMatrixTestPattern::Full)
    {
        _ledMatrixTest.current = _ledMatrixTest.selected;
        const auto index = static_cast<uint8_t>(_ledMatrixTest.current) - FirstTestPattern;
        patternElapsedMs %= LedMatrixTestDurationsMs[index];
        return;
    }

    for (auto pattern = FirstTestPattern; pattern <= LastTestPattern; ++pattern)
    {
        const auto duration = LedMatrixTestDurationsMs[pattern - FirstTestPattern];
        if (patternElapsedMs < duration)
        {
            _ledMatrixTest.current = static_cast<LedMatrixTestPattern>(pattern);
            return;
        }
        patternElapsedMs -= duration;
    }
    finishLedMatrixTest(nowMs);
}

uint8_t DisplayEngine::renderLedMatrixTest(uint32_t patternElapsedMs)
{
    using Pattern = LedMatrixTestPattern;
    auto white = MatrixColors::Black;
    white.w = 255;
    switch (_ledMatrixTest.current)
    {
        case Pattern::Red:
            _frameBuffer.clear(MatrixColors::Red);
            break;
        case Pattern::Green:
            _frameBuffer.clear(MatrixColors::Green);
            break;
        case Pattern::Blue:
            _frameBuffer.clear(MatrixColors::Blue);
            break;
        case Pattern::White:
            _frameBuffer.clear(white);
            break;
        case Pattern::Checkerboard:
        case Pattern::InverseCheckerboard:
        {
            const int parity = _ledMatrixTest.current == Pattern::InverseCheckerboard ? 1 : 0;
            _frameBuffer.clear();
            for (int16_t y = 0; y < FrameBuffer::Height; ++y)
                for (int16_t x = (y + parity) % 2; x < FrameBuffer::Width; x += 2)
                    _frameBuffer.setPixel(x, y, white);
            break;
        }
        case Pattern::HorizontalBar:
        {
            const auto row = static_cast<int16_t>(patternElapsedMs / HorizontalBarStepMs);
            _frameBuffer.clear();
            for (int16_t x = 0; x < FrameBuffer::Width; ++x)
                _frameBuffer.setPixel(x, row, white);
            break;
        }
        case Pattern::VerticalBar:
            _frameBuffer.clear();
            _graphics.drawVerticalLine(static_cast<int16_t>(patternElapsedMs / VerticalBarStepMs),
                                       0, FrameBuffer::Height, white);
            break;
        case Pattern::SerpentineChase:
        {
            const auto index = patternElapsedMs / SerpentineChaseStepMs;
            const auto row = static_cast<int16_t>(index / FrameBuffer::Width);
            const auto offset = static_cast<int16_t>(index % FrameBuffer::Width);
            const auto column = row % 2 == 0 ? offset : FrameBuffer::Width - 1 - offset;
            _frameBuffer.clear();
            _frameBuffer.setPixel(column, row, white);
            break;
        }
        case Pattern::BrightnessRamp:
        {
            _frameBuffer.clear(white);
            // Leave one nominal frame at each endpoint within the five-second phase.
            constexpr uint32_t FrameMs = (1000 + TargetFps - 1) / TargetFps;
            const auto elapsed = std::clamp(patternElapsedMs, FrameMs, BrightnessRampMs - FrameMs);
            return static_cast<uint8_t>((elapsed - FrameMs) * 255 / (BrightnessRampMs - 2 * FrameMs));
        }
        case Pattern::Off:
        case Pattern::None:
        case Pattern::Full:
            _frameBuffer.clear();
            return 0;
    }
    return PostConfig{}.brightness;
}

bool DisplayEngine::toggleBackgroundEffects()
{
    if (!isDisplayTaskContext() || (isModalViewActive() && !temporaryViewActive()))
        return false;

    _backgroundEffectsEnabled = !_backgroundEffectsEnabled;
    _previousFrameValid = false;
    return true;
}

bool DisplayEngine::explicitDisableApplies() const
{
    return _displayDisabled && (!isModalViewActive() || temporaryViewActive());
}

bool DisplayEngine::resumeDisplayBlanking(uint64_t nowMs)
{
    if (!_displayBlanked)
        return false;
    _displayBlanked = false;
    const auto pausedMs = nowMs - _displayBlankedAt;
    if (temporaryViewActive())
    {
        _temporaryStatusStartedMs += pausedMs;
        _modalView->resumeAfterPause(pausedMs);
    }
    else
        resumeNormalAfterPause(pausedMs);
    _previousFrameValid = false;
    Serial.println("[PRESENCE-DISPLAY] presentation resumed");
    return true;
}

bool DisplayEngine::registerButtonActivity()
{
    if (!isDisplayTaskContext())
        return false;
    const auto nowMs = monotonicMs();
    // A presence snapshot earlier in this dispatch can end OFF before the frame resumes.
    const bool wasOff = _presence.noteActivity(nowMs);
    if (explicitDisableApplies() || _presence.outputState() == PresenceController::State::Off)
        return wasOff;
    if (!resumeDisplayBlanking(nowMs))
        return false;
    _presenceResumed = true;
    return wasOff;
}

void DisplayEngine::resumeNormalAfterPause(uint64_t pausedMs)
{
    if (!pausedMs)
        return;
    _viewStartMs += pausedMs;
    if (View* view = getActiveView())
        view->resumeAfterPause(pausedMs);
}

void DisplayEngine::setTargetBrightness(
    uint8_t brightness
)
{
    _targetBrightness.store(
        brightness,
        std::memory_order_relaxed
    );
}

uint8_t DisplayEngine::getTargetBrightness() const
{
    return _targetBrightness.load(
        std::memory_order_relaxed
    );
}

bool DisplayEngine::configureBrightness(
    const BrightnessConfig& config, uint32_t staleTimeoutMs)
{
    if (_taskHandle != nullptr)
    {
        Serial.println(
            "[DISPLAY] Cannot configure startup brightness "
            "after task start"
        );

        return false;
    }

    _automaticBrightness.configure(config, staleTimeoutMs);
    _automaticBrightness.setCorrection(config.automaticCorrectionPercent);
    _automaticBrightness.update(monotonicMs());

    const uint8_t initialBrightness =
        config.mode == BrightnessMode::Manual
            ? BrightnessAdjustment::manualLevel(config.manualPercent)
            : _automaticBrightness.target();

    _brightnessMode = config.mode;
    _brightnessTransitionMs = config.transitionMs;

    _targetBrightness.store(
        initialBrightness,
        std::memory_order_relaxed
    );

    _brightnessController.setImmediate(
        initialBrightness
    );

    configureGammaCorrection(config.gammaTenths);
    _driver.setBrightness(mapBrightness(initialBrightness));

    Serial.printf(
        "[DISPLAY] Brightness mode: %s\r\n",
        config.mode == BrightnessMode::Manual
            ? "Manual"
            : "Automatic"
    );

    Serial.printf(
        "[DISPLAY] Initial brightness: %u\r\n",
        static_cast<unsigned>(initialBrightness)
    );

    Serial.printf(
        "[DISPLAY] Brightness transition: %u ms\r\n",
        static_cast<unsigned>(_brightnessTransitionMs)
    );

    return true;
}

// --------------------------------------------------
// Main rendering task
// --------------------------------------------------

bool DisplayEngine::processFlashWriteCoordination()
{
    using State = FlashWriteCoordinator::State;
    const auto status = _flashWriteCoordinator.status();
    switch (status.state)
    {
        case State::Idle:
#if MATRIX_FLASH_RESUME_HOLDOFF_MS > 0
            if (_flashResumeHoldoffActive)
            {
                const auto nowUs = static_cast<uint64_t>(esp_timer_get_time());
                if (nowUs - _flashResumeHoldoffStartedUs < FlashResumeHoldoffUs)
                    return false;
                _flashResumeHoldoffActive = false;
            }
#endif
            return true;

        case State::DrainRequested:
#if MATRIX_FLASH_PROTECTION_TRACE
            FlashProtectionTrace::record(FlashProtectionTrace::Kind::AdmissionClosed, status.generation);
#endif
            if (_completedDrainGeneration != status.generation)
            {
                if (!_driver.isTransmissionComplete())
                    return false;
                _completedDrainGeneration = status.generation;
                _drainReadyAtUs = esp_timer_get_time() + TransmissionSettleUs;
#if MATRIX_FLASH_PROTECTION_TRACE
                FlashProtectionTrace::record(FlashProtectionTrace::Kind::BackendReady, status.generation);
#endif
            }
            if (esp_timer_get_time() >= _drainReadyAtUs)
            {
                if (_driver.isTransmissionComplete())
                    _flashWriteCoordinator.acknowledgeDrain(status.generation);
                else
                    _completedDrainGeneration = 0;
            }
            return false;

        case State::Protected:
            return false;

        case State::ResumeRequested:
            if (!_flashWriteCoordinator.completeResume(status.generation))
                return false;
            _forcePhysicalRefresh = true;
#if MATRIX_FLASH_RESUME_HOLDOFF_MS > 0
            _flashResumeHoldoffStartedUs = static_cast<uint64_t>(esp_timer_get_time());
            _flashResumeHoldoffActive = true;
            return false;
#else
            // A new request can arrive this frame, but only this task can
            // acknowledge it, after polling completion again for its generation.
            return true;
#endif
    }
    return false;
}

bool DisplayEngine::pendingRefreshReady() const
{
    return (!_forcePhysicalRefresh || _driver.isTransmissionComplete()) &&
        _flashWriteCoordinator.status().state == FlashWriteCoordinator::State::Idle;
}

#if defined(_MSC_VER)
__declspec(noinline)
#else
__attribute__((noinline))
#endif
void DisplayEngine::applyPendingPolicies()
{
    BrightnessConfig nextPolicy;
    PresenceConfig nextPresencePolicy;
    portENTER_CRITICAL(&_brightnessPolicyLock);
    const bool policyReady = _brightnessPolicyReady;
    uint32_t nextStaleTimeoutMs = 0;
    if (policyReady)
    {
        nextPolicy = _pendingBrightnessPolicy;
        nextStaleTimeoutMs = _pendingStaleTimeoutMs;
        _brightnessPolicyReady = false;
    }
    const bool presencePolicyReady = _presencePolicyReady;
    if (presencePolicyReady)
    {
        nextPresencePolicy = _pendingPresencePolicy;
        _presencePolicyReady = false;
    }
    if (_measurementPolicyReady)
    {
        _measurementFreshness.configure(_pendingMeasurementPolicy);
        _measurementPolicyReady = false;
    }
    portEXIT_CRITICAL(&_brightnessPolicyLock);
    const auto ambientPolicy = _measurementFreshness.policy().ambient;
    const auto& ambient = _automaticBrightness.latest();
    if (!ambientPolicy.enabled && (ambient.valid || ambient.available))
    {
        const auto now = monotonicMs();
        _automaticBrightness.observe(MeasurementFreshness::evaluateAmbient(ambient, ambientPolicy, now), now);
    }
    if (presencePolicyReady)
        _presence.configure(nextPresencePolicy);
    if (policyReady)
    {
        _automaticBrightness.configure(nextPolicy, nextStaleTimeoutMs);
        _brightnessTransitionMs = nextPolicy.transitionMs;
        configureGammaCorrection(nextPolicy.gammaTenths);
    }
}

#if defined(_MSC_VER)
__declspec(noinline)
#else
__attribute__((noinline))
#endif
void DisplayEngine::reportDisplayState(uint64_t nowMs, PresenceController::State output, bool manual,
                                       uint8_t targetBrightness, uint8_t currentBrightness, uint8_t restricted,
                                       PresenceController::State& lastOutput, PresenceController::Reason& lastReason,
                                       const char*& reportedState, uint64_t& brightnessReportMs)
{
    const auto reason = _presence.reason();
    if (output != lastOutput || reason != lastReason)
    {
        static constexpr const char* states[] = {"ACTIVE", "DIMMED", "OFF"};
        static constexpr const char* reasons[] = {"initialising", "disabled", "unavailable",
                                                 "stale", "present", "absence timer"};
        Serial.printf("[PRESENCE-DISPLAY] %s: %s; normal=%u restricted=%u\r\n",
                      states[static_cast<size_t>(output)], reasons[static_cast<size_t>(reason)],
                      static_cast<unsigned>(currentBrightness), static_cast<unsigned>(restricted));
        lastOutput = output;
        lastReason = reason;
    }

    static constexpr const char* states[] = {"AUTO_WAITING", "AUTO_TRACKING", "AUTO_HOLD", "AUTO_FALLBACK"};
    const char* state = manual ? "MANUAL" : states[static_cast<size_t>(_automaticBrightness.state())];
    if (state != reportedState || nowMs - brightnessReportMs >= 5000)
    {
        reportedState = state;
        brightnessReportMs = nowMs;
        const auto& sample = _automaticBrightness.latest();
        Serial.printf("[BRIGHTNESS] mode=%s state=%s raw=%.2f filtered=%.2f valid=%u available=%u "
                      "fresh=%u base=%.2f%% correction=%u%% candidate=%u target=%u current=%u effective=%u\r\n",
                      manual ? "manual" : "automatic", state, static_cast<double>(sample.lux),
                      static_cast<double>(_automaticBrightness.filteredLux()), static_cast<unsigned>(sample.valid),
                      static_cast<unsigned>(sample.available),
                      static_cast<unsigned>(_automaticBrightness.hasFilteredSample()),
                      static_cast<double>(_automaticBrightness.basePercent()),
                      static_cast<unsigned>(_automaticBrightness.correction()),
                      static_cast<unsigned>(_automaticBrightness.candidate()), static_cast<unsigned>(targetBrightness),
                      static_cast<unsigned>(currentBrightness),
                      static_cast<unsigned>(_driver.getPowerStatus().effectiveBrightness));
    }
}

#if defined(_MSC_VER)
__declspec(noinline)
#else
__attribute__((noinline))
#endif
void DisplayEngine::reportDisplayStatistics(uint64_t nowMs, uint8_t currentBrightness, uint64_t& statsStartMs,
                                            uint32_t& renderedFrames, uint32_t& transmittedFrames,
                                            uint64_t& completedAtWindowStart)
{
    const uint64_t statsElapsed =
        nowMs - statsStartMs;

    if (statsElapsed >= 10000ULL)
    {
        const float fps =
            renderedFrames * 1000.0f /
            statsElapsed;

        const auto tx = _driver.transmissionDiagnostics();
        const float completedFps =
            (tx.completed - completedAtWindowStart) * 1000.0f / statsElapsed;
        _driver.publishDisplayStatistics({
            statsElapsed, nowMs, tx.accepted, tx.completed, tx.failed, tx.timedOut,
            fps, completedFps, TargetFps, true
        });
        completedAtWindowStart = tx.completed;

        Serial.printf(
            "[DISPLAY] FPS: %.1f, "
            "rendered: %lu, "
            "transmitted: %lu, "
            "stack free: %lu bytes\r\n",

            fps,

            static_cast<unsigned long>(
                renderedFrames
            ),

            static_cast<unsigned long>(
                transmittedFrames
            ),

            static_cast<unsigned long>(
                uxTaskGetStackHighWaterMark(nullptr)
            )
        );

        const PowerStatus& power =
            _driver.getPowerStatus();

        Serial.printf(
            "[POWER] Target: %u, "
            "normal: %u, "
            "current: %u, "
            "effective: %u, "
            "requested: %lu mA, "
            "estimated: %lu mA, "
            "limited: %s\r\n",

            static_cast<unsigned>(
                _brightnessController.getTarget()
            ),

            static_cast<unsigned>(currentBrightness),

            static_cast<unsigned>(
                power.requestedBrightness
            ),

            static_cast<unsigned>(
                power.effectiveBrightness
            ),

            static_cast<unsigned long>(
                power.requestedCurrentMa
            ),

            static_cast<unsigned long>(
                power.effectiveCurrentMa
            ),

            power.limitingActive ? "YES" : "NO"
        );

        if (!power.limitAchievable)
        {
            Serial.println(
                "[POWER] ERROR: Current limit below idle current"
            );
        }

        renderedFrames = 0;
        transmittedFrames = 0;
        statsStartMs = nowMs;
    }
}

void DisplayEngine::run()
{
    Serial.printf(
        "[DISPLAY] Task running on core %d\r\n",
        xPortGetCoreID()
    );

    Serial.printf(
        "[DISPLAY] Target frame rate: %lu FPS\r\n",
        static_cast<unsigned long>(TargetFps)
    );

    Serial.printf(
        "[DISPLAY] Registered views: %u\r\n",
        static_cast<unsigned>(
            _viewRegistry.count()
        )
    );

    Serial.printf(
        "[DISPLAY] Sequence entries: %u\r\n",
        static_cast<unsigned>(
            _displaySequence.count()
        )
    );

    Serial.printf(
        "[DISPLAY] Enabled entries: %u\r\n",
        static_cast<unsigned>(
            _displaySequence.availableCount()
        )
    );

    Serial.printf(
        "[DISPLAY] Sequence duration: %llu ms\r\n",
        static_cast<unsigned long long>(
            _displaySequence.totalDurationMs()
        )
    );

    startAvailableView(monotonicMs());

    TickType_t lastWakeTime =
        xTaskGetTickCount();

    // Fractional tick accumulator.

    uint32_t tickRemainder = 0;

    uint32_t renderedFrames = 0;
    uint32_t transmittedFrames = 0;
    uint64_t completedAtWindowStart = _driver.transmissionDiagnostics().completed;
    // This requests the current output, so a visibility change replaces pending work.
    bool submissionPending = false;

    uint64_t statsStartMs =
        monotonicMs();

    const char* reportedState = nullptr;
    uint64_t brightnessReportMs = statsStartMs;
    Serial.println("[PRESENCE-DISPLAY] controller initialised");
    auto lastOutput = PresenceController::State::Active;
    auto lastReason = PresenceController::Reason::Initialising;

    for (;;)
    {
        updateProvisioningView();
        if (_modalView && !temporaryViewActive() && _modalView->modalExpired(monotonicMs()))
            dismissModalView();

        applyPendingPolicies();

        uint32_t gestureCutoffMs = 0;
        const bool cutoffValid = _buttonService && _buttonService->publicationWatermark(gestureCutoffMs);
        _eventDispatcher.dispatchPending();
        const auto schedulerConsumer = _schedulerConsumer.load(std::memory_order_acquire);
        if (schedulerConsumer != EventSchedulerTypes::InvalidConsumer && _eventScheduler.registrationFrozen())
            _eventScheduler.dispatchPending(schedulerConsumer);
        if (_inputController)
            _inputController->updateGestures(cutoffValid &&
                !_eventScheduler.hasPendingNotification(schedulerConsumer, AppTopics::ButtonStateChanged),
                gestureCutoffMs);
#if MATRIX_CLOCK_HTTP
        auto* displayCommand = configurationMailbox.claim(true);
        const auto* testCommand = displayCommand ? std::get_if<DisplayTestCommand>(&displayCommand->data) : nullptr;
        const auto* navigation = displayCommand ? std::get_if<DisplayNavigation>(&displayCommand->data) : nullptr;
        const bool setEnabled = navigation && navigation->setEnabled;
        if (setEnabled)
        {
            const bool accepted = navigation->enabled == isDisplayEnabled() || toggleDisplay();
            displayCommand->result = accepted ? ConfigurationUpdateResult::Success :
                ConfigurationUpdateResult::OperationConflict;
        }
        if (testCommand)
        {
            const bool accepted = testCommand->selection == LedMatrixTestPattern::None
                ? stopLedMatrixTest() : startLedMatrixTest(testCommand->selection);
            displayCommand->result = accepted ? ConfigurationUpdateResult::Success :
                ConfigurationUpdateResult::OperationConflict;
        }
#endif
        const uint64_t nowMs = monotonicMs();
        _automaticBrightness.update(nowMs);
        const bool manual = _brightnessMode == BrightnessMode::Manual;
        if (!manual)
            setTargetBrightness(_automaticBrightness.target());

        // Process the latest brightness request.

        const uint8_t targetBrightness =
            _targetBrightness.load(
                std::memory_order_relaxed
            );

        _brightnessController.setTarget(
            targetBrightness,
            nowMs,
            _brightnessTransitionMs
        );

        _brightnessController.update(nowMs);

        const uint8_t currentBrightness =
            _brightnessController.getCurrent();

        if (_overlay.expired(nowMs))
            resumeNormalAfterPause(_overlay.dismiss(nowMs));

        _presence.setInteractionOverride((isModalViewActive() && !temporaryViewActive()) ||
                                         _overlay.active(), nowMs);
        _presence.update(nowMs);
        const auto output = _presence.outputState();
        uint32_t patternElapsedMs = 0;
        updateLedMatrixTest(nowMs, patternElapsedMs);
        const bool testing = _ledMatrixTest.active();
        const bool blankOutput = !testing &&
            (explicitDisableApplies() || output == PresenceController::State::Off);
        const uint8_t restricted = testing ? renderLedMatrixTest(patternElapsedMs)
            : blankOutput ? 0 : _presence.restrictBrightness(mapBrightness(currentBrightness), output);
        _driver.setBrightness(restricted);
        const bool transmissionAllowed = processFlashWriteCoordination();
        if (blankOutput)
        {
            const bool enteringBlank = !_displayBlanked;
            if (enteringBlank)
            {
                _displayBlanked = true;
                _displayBlankedAt = nowMs;
                submissionPending = true;
                Serial.println("[PRESENCE-DISPLAY] presentation suspended");
            }
        }
        else if (!testing)
        {
            if (resumeDisplayBlanking(nowMs) || _presenceResumed)
                reconcileAvailability(nowMs);
            else
                updateActiveView(nowMs);
            _presenceResumed = false;

            if (_overlay.active())
                _overlay.render(_graphics, nowMs);
            else
            {
                View* activeView = getActiveView();
                if (activeView)
                {
                    auto background = activeView->backgroundFrame(nowMs);
                    if (!restricted || (!_backgroundEffectsEnabled &&
                                        (!isModalViewActive() || temporaryViewActive())))
                        background.animation = nullptr;
                    BackgroundRenderer::render(_frameBuffer, background);
                }
                else
                    BackgroundRenderer::render(_frameBuffer, MatrixColors::Black);
                if (activeView)
                    activeView->renderFrame(_graphics, nowMs);
            }
        }
        if (!blankOutput)
        {
            ++renderedFrames;

            if (BoardConfig::LED_FRAME_REFRESH_INTERVAL_MS > 0 &&
                nowMs - _lastTransmissionMs >= BoardConfig::LED_FRAME_REFRESH_INTERVAL_MS)
                _forcePhysicalRefresh = true;
        }

        const bool submissionRequested = submissionPending || _forcePhysicalRefresh ||
            (!blankOutput && frameChanged());
        if (!submissionRequested && transmissionAllowed && pendingRefreshReady())
            _driver.isTransmissionComplete();
        const bool submitNow = submissionRequested && transmissionAllowed && pendingRefreshReady();
#if MATRIX_FLASH_PROTECTION_TRACE
        const bool suppressedTransmission = submissionRequested && !submitNow &&
            (!transmissionAllowed ||
             _flashWriteCoordinator.status().state != FlashWriteCoordinator::State::Idle);
#endif
        if (submitNow)
        {
            using Result = LedMatrixDriver::SubmissionResult;
            const auto result = blankOutput ? _driver.clear(_forcePhysicalRefresh)
                                            : _driver.show(_frameBuffer, _forcePhysicalRefresh);
            submissionPending = result == Result::Busy || result == Result::Failed;
            if (!submissionPending)
                saveFrame(blankOutput);
            if (result == Result::Accepted)
            {
                _forcePhysicalRefresh = false;
                _lastTransmissionMs = monotonicMs();
                ++transmittedFrames;
            }
        }
        if (!blankOutput && !testing)
            updateTemporaryCompletion(nowMs);

#if MATRIX_FLASH_PROTECTION_TRACE
        FlashProtectionTrace::frame(!blankOutput, suppressedTransmission);
        FlashProtectionTrace::flush();
#endif

#if MATRIX_CLOCK_HTTP
        if (navigation && !setEnabled)
            displayCommand->result = advanceToNextView(true) ? ConfigurationUpdateResult::Success :
                ConfigurationUpdateResult::OperationConflict;
        if (displayCommand || restDevelopmentServer.needsRuntime())
        {
            RestReadModel::Runtime runtime;
            if (!isModalViewActive() && !_overlay.active())
            {
                const auto* active = getActiveView();
                for (const auto* id : NormalViewIds)
                    if (active && _viewRegistry.findView(id) == active)
                        runtime.viewId = id;
            }
            runtime.mode = static_cast<uint8_t>(_mode);
            runtime.presence = static_cast<uint8_t>(output);
            runtime.outputBrightness = blankOutput ? 0 : _driver.getEffectiveBrightness();
            runtime.automatic = !manual;
            runtime.overlay = _overlay.active();
            runtime.enabled = isDisplayEnabled();
            const auto test = ledMatrixTestState();
            runtime.testActive = test.active();
            runtime.testSelection = test.selected;
            runtime.testPattern = test.current;
            runtime.ready = true;
            runtime.policy = _measurementFreshness.policy();
            runtime.telemetry = _telemetry;
            restDevelopmentServer.publishRuntime(runtime);
            if (displayCommand)
            {
                displayCommand->data.emplace<DisplayNavigation>(static_cast<const DisplayNavigation&>(runtime));
                configurationMailbox.complete();
            }

            static uint64_t lastStackSample = 0;
            if (nowMs - lastStackSample >= 1000)
            {
                restDevelopmentServer.publishStack(uxTaskGetStackHighWaterMark(nullptr), 0);
                lastStackSample = nowMs;
            }
        }
#endif
        reportDisplayState(nowMs, output, manual, targetBrightness, currentBrightness, restricted,
                           lastOutput, lastReason, reportedState, brightnessReportMs);
        reportDisplayStatistics(nowMs, currentBrightness, statsStartMs, renderedFrames,
                                transmittedFrames, completedAtWindowStart);

        // Maintain an average of 30 FPS even when
        // the frame interval is a fractional tick.

        tickRemainder += configTICK_RATE_HZ;

        TickType_t frameTicks =
            tickRemainder / TargetFps;

        tickRemainder %= TargetFps;

        if (frameTicks == 0)
        {
            frameTicks = 1;
        }

        // Recover gracefully from a missed deadline.

        const TickType_t currentTick =
            xTaskGetTickCount();

        if ((currentTick - lastWakeTime)
            >= frameTicks)
        {
            lastWakeTime = currentTick;

            vTaskDelay(1);
        }
        else
        {
            vTaskDelayUntil(
                &lastWakeTime,
                frameTicks
            );
        }
    }
}

