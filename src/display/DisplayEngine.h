#pragma once

#ifndef MATRIX_FLASH_RESUME_HOLDOFF_MS
#define MATRIX_FLASH_RESUME_HOLDOFF_MS 0
#endif

#include <cstddef>
#include <cstdint>
#include <atomic>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "../config/BrightnessConfig.h"

#include "../events/EventDispatcher.h"
#include "../events/EventScheduler.h"

#include "../graphics/FrameBuffer.h"
#include "../graphics/Graphics.h"

#include "../views/View.h"

#include "LedMatrixDriver.h"
#include "BrightnessController.h"
#include "AutomaticBrightness.h"
#include "PresenceController.h"
#include "MeasurementFreshness.h"
#include "TemporaryOverlay.h"
#include "ViewRegistry.h"
#include "DisplaySequence.h"

enum class DisplayMode : uint8_t
{
    Sequence,
    Manual,
    Modal
};

enum class ModalExitBehavior : uint8_t { RestartSequence, ResumeSequence };

enum class LedMatrixTestPattern : uint8_t
{
    None, Full, Red, Green, Blue, White, Checkerboard, InverseCheckerboard,
    HorizontalBar, VerticalBar, SerpentineChase, BrightnessRamp, Off
};

struct LedMatrixTestState
{
    LedMatrixTestPattern selected = LedMatrixTestPattern::None;
    LedMatrixTestPattern current = LedMatrixTestPattern::None;

    bool active() const { return selected != LedMatrixTestPattern::None; }
};

struct BrightnessOverlayConfig;
class FlashWriteCoordinator;
class ProvisioningView;
class ButtonService;
class InputController;
class TelemetryService;

class DisplayEngine : public SchedulerEventListener
{
public:
    DisplayEngine(
        FrameBuffer& frameBuffer,
        Graphics& graphics,
        LedMatrixDriver& driver,
        FlashWriteCoordinator& flashWriteCoordinator,
        EventDispatcher& eventDispatcher,
        EventScheduler& eventScheduler,
        const ViewRegistry& viewRegistry,
        DisplaySequence& displaySequence
    );

    DisplayEngine(const DisplayEngine&) = delete;

    DisplayEngine& operator=(
        const DisplayEngine&
    ) = delete;

    bool begin();
    TaskHandle_t taskHandle() const { return _taskHandle; }
    // Called once during startup, before scheduler registration is frozen.
    void setSchedulerConsumer(EventScheduler::ConsumerId consumer)
    {
        _schedulerConsumer.store(consumer, std::memory_order_release);
    }

    void setTargetBrightness(uint8_t brightness);

    uint8_t getTargetBrightness() const;

    bool activateModalView(const char* viewId);
    bool activateModalView(View& view, ModalExitBehavior exit = ModalExitBehavior::RestartSequence);

    bool dismissModalView();
    bool activateTemporaryView(const char* id);
    bool temporaryViewActive() const;
    bool dismissTemporaryView();

    bool isModalViewActive() const;
    bool isModalViewActive(const View& view) const;
    void configureProvisioning(ProvisioningView& view) { _provisioningView = &view; }
    void configureButtonInput(const ButtonService& service, InputController& controller)
    {
        _buttonService = &service;
        _inputController = &controller;
    }
    bool isProvisioningViewActive() const;
    void cancelProvisioning();
    bool isOverlayActive() const { return _overlay.active(); }
    uint32_t modalGeneration() const { return _modalGeneration; }

    bool advanceToNextView(bool requireUnobstructed = false);
    bool advanceToPreviousView(bool requireUnobstructed = false);
    bool toggleAutomaticCycling();
    bool isAutomaticCyclingEnabled() const { return _automaticCyclingEnabled; }
    bool toggleBackgroundEffects();
    bool isBackgroundEffectsEnabled() const { return _backgroundEffectsEnabled; }
    void setViewAvailability(const ViewModes& modes, uint8_t appendedViews = 0);
    void replaceSequence(const DisplaySequenceConfig& sequence, const ViewModes& modes);
    uint64_t normalPresentationTime() const;
    uint64_t configurationPresentationTime(const View& view, uint64_t normalTime) const;
    void updateBrightnessOverlay(const BrightnessOverlayConfig& config);
    void applyManualBrightness(uint8_t percent);
    void applyBrightnessMode(BrightnessMode mode, uint8_t manualPercent);
    void applyAutomaticCorrection(uint8_t percent);
    void onNotification(const NotificationContext& context) override;
    void setTelemetryService(const TelemetryService& telemetry) { _telemetry = &telemetry; }
    void configurePresence(const PresenceConfig& config);
    void configureMeasurementFreshness(const MeasurementFreshness::Policy& policy);
    bool registerButtonActivity();
    bool toggleDisplay();
    // Display-task-only operations. Select Full to run the complete sequence.
    bool startLedMatrixTest(LedMatrixTestPattern selection);
    bool stopLedMatrixTest();
    // Returns inactive outside the display task.
    LedMatrixTestState ledMatrixTestState() const;
    bool isDisplayEnabled() const { return !_displayDisabled; }
    bool isDisplayBlanked() const { return _displayBlanked; }
    bool isPresenceBlanked() const
    {
        return _displayBlanked && _presence.outputState() == PresenceController::State::Off;
    }
    void submitBrightnessPolicy(const BrightnessConfig& config, uint32_t staleTimeoutMs);
    void showOverlay(const ContentRun* runs, size_t count, const ViewAppearanceConfig& appearance,
                     uint32_t durationMs);
    void dismissOverlay();

    bool configureManualViewTimeout(uint32_t timeoutMs);

    bool configureBrightness(
        const BrightnessConfig& config, uint32_t staleTimeoutMs
    );    

private:
    FrameBuffer& _frameBuffer;
    Graphics& _graphics;
    LedMatrixDriver& _driver;
    FlashWriteCoordinator& _flashWriteCoordinator;

    EventDispatcher& _eventDispatcher;
    EventScheduler& _eventScheduler;
    std::atomic<EventScheduler::ConsumerId> _schedulerConsumer{EventSchedulerTypes::InvalidConsumer};

    const ViewRegistry& _viewRegistry;
    DisplaySequence& _displaySequence;

    DisplayMode _mode = DisplayMode::Sequence;
    bool _automaticCyclingEnabled = true;
    bool _automaticCyclingPending = false;
    bool _backgroundEffectsEnabled = true;

    TemporaryOverlay _overlay;

    DisplayMode _suspendedMode = DisplayMode::Sequence;
    ModalExitBehavior _modalExit = ModalExitBehavior::RestartSequence;
    bool _temporaryModal = false;
    PresentationStatus _temporaryStatus = PresentationStatus::Unevaluated;
    uint32_t _modalGeneration = 0;
    uint64_t _modalStartedMs = 0;
    uint64_t _temporaryStatusStartedMs = 0;
    View* _modalView = nullptr;    
    View* _temporaryUnderlyingView = nullptr;
    ProvisioningView* _provisioningView = nullptr;
    const ButtonService* _buttonService = nullptr;
    InputController* _inputController = nullptr;

    size_t _activeSequenceIndex = 0;

    uint64_t _viewStartMs = 0;
    uint32_t _manualViewTimeoutMs = 0;

    TaskHandle_t _taskHandle = nullptr;

    MatrixColor _previousFrame[
        FrameBuffer::PixelCount
    ]{};

    bool _previousFrameValid = false;
    uint64_t _ledMatrixTestStartedMs = 0;
    LedMatrixTestState _ledMatrixTest;

    BrightnessController _brightnessController;
    BrightnessMode _brightnessMode = BrightnessMode::Automatic;
    AutomaticBrightness _automaticBrightness;
    portMUX_TYPE _brightnessPolicyLock = portMUX_INITIALIZER_UNLOCKED;
    BrightnessConfig _pendingBrightnessPolicy;
    uint32_t _pendingStaleTimeoutMs = 0;
    bool _brightnessPolicyReady = false;

    MeasurementFreshness _measurementFreshness{monotonicMs};
    const TelemetryService* _telemetry = nullptr;
    MeasurementFreshness::Policy _pendingMeasurementPolicy;
    bool _measurementPolicyReady = false;

    PresenceController _presence;
    PresenceConfig _pendingPresencePolicy;
    bool _presencePolicyReady = false;
    bool _displayDisabled = false;
    bool _displayBlanked = false;
    bool _presenceResumed = false;
    uint64_t _displayBlankedAt = 0;

    std::atomic<uint8_t> _targetBrightness;

    uint8_t _previousBrightness;
    uint8_t _gammaTenths = 10;
    uint8_t _gammaTable[256]{};

    void configureGammaCorrection(uint8_t gammaTenths);
    uint8_t mapBrightness(uint8_t brightness) const;

    uint64_t _lastTransmissionMs = 0;
    uint64_t _completedDrainGeneration = 0;
    int64_t _drainReadyAtUs = 0;
    bool _forcePhysicalRefresh = false;
#if MATRIX_FLASH_RESUME_HOLDOFF_MS > 0
    bool _flashResumeHoldoffActive = false;
    uint64_t _flashResumeHoldoffStartedUs = 0;
#endif

    uint32_t _brightnessTransitionMs =
        BoardConfig::LED_BRIGHTNESS_TRANSITION_MS;    

    static void taskEntry(void* parameter);

    void run();
    void applyPendingPolicies();
    void reportDisplayState(uint64_t nowMs, PresenceController::State output, bool manual,
                            uint8_t targetBrightness, uint8_t currentBrightness, uint8_t restricted,
                            PresenceController::State& lastOutput, PresenceController::Reason& lastReason,
                            const char*& reportedState, uint64_t& brightnessReportMs);
    void reportDisplayStatistics(uint64_t nowMs, uint8_t currentBrightness, uint64_t& statsStartMs,
                                 uint32_t& renderedFrames, uint32_t& transmittedFrames,
                                 uint64_t& completedAtWindowStart);
    bool processFlashWriteCoordination();
    bool pendingRefreshReady() const;
    void finishLedMatrixTest(uint64_t nowMs);
    void updateLedMatrixTest(uint64_t nowMs, uint32_t& patternElapsedMs);
    uint8_t renderLedMatrixTest(uint32_t patternElapsedMs);
    void updateProvisioningView();
    void exitModalTarget(uint64_t nowMs);
    void restoreTemporaryUnderlying(uint64_t nowMs);
    void updateTemporaryCompletion(uint64_t nowMs);
    bool advanceManualView(SequenceDirection direction, bool requireUnobstructed);
    void applyPendingAutomaticCycling(uint64_t nowMs);

    void activateView(
        size_t index,
        uint64_t nowMs
    );

    void updateActiveView(
        uint64_t nowMs
    );

    bool explicitDisableApplies() const;
    bool resumeDisplayBlanking(uint64_t nowMs);
    void resumeNormalAfterPause(uint64_t pausedMs);
    void selectSequenceEntry(size_t index, uint64_t nowMs);
    void startAvailableView(uint64_t nowMs);
    void reconcileAvailability(uint64_t nowMs);

    bool frameChanged() const;

    void saveFrame(bool blankOutput);

    View* getActiveView() const;
    View* getUnderlyingView() const;

    bool isDisplayTaskContext() const;    

    static uint64_t monotonicMs();
};
