
#include "DisplayEngine.h"

#include <Arduino.h>
#include <esp_timer.h>

namespace
{
    constexpr uint32_t TargetFps = 30;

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
    EventDispatcher& eventDispatcher
)
    : _frameBuffer(frameBuffer),
      _graphics(graphics),
      _driver(driver),
      _views{},
      _viewCount(0),
      _activeViewIndex(0),
      _viewStartMs(0),
      _taskHandle(nullptr),
      _previousFrame{},
      _previousFrameValid(false),
      _brightnessController(BoardConfig::LED_DEFAULT_BRIGHTNESS),
      _targetBrightness(BoardConfig::LED_DEFAULT_BRIGHTNESS),
      _previousBrightness(BoardConfig::LED_DEFAULT_BRIGHTNESS),
      _eventDispatcher(eventDispatcher)
{
}

// --------------------------------------------------
// View registration
// --------------------------------------------------

bool DisplayEngine::addView(
    View& view,
    uint32_t durationMs
)
{
    // Registration is only permitted before startup.
    if (_taskHandle != nullptr)
    {
        return false;
    }

    if (_viewCount >= MaxViews ||
        durationMs == 0)
    {
        return false;
    }

    _views[_viewCount].view = &view;
    _views[_viewCount].durationMs = durationMs;

    _viewCount++;

    return true;
}

// --------------------------------------------------
// Task startup
// --------------------------------------------------

bool DisplayEngine::begin()
{
    if (_taskHandle != nullptr ||
        _viewCount == 0)
    {
        return false;
    }

    _previousFrameValid = false;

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
    uint8_t index,
    uint64_t nowMs
)
{
    _activeViewIndex = index;
    _viewStartMs = nowMs;

    View& view =
        *_views[_activeViewIndex].view;

    view.onEnter(nowMs);

    Serial.printf(
        "[DISPLAY] View: %s, duration: %lu ms\r\n",
        view.name(),
        static_cast<unsigned long>(
            _views[_activeViewIndex].durationMs
        )
    );
}

// --------------------------------------------------
// Automatic view cycling
// --------------------------------------------------

void DisplayEngine::updateActiveView(
    uint64_t nowMs
)
{
    const ViewEntry& current =
        _views[_activeViewIndex];

    const uint64_t elapsed =
        nowMs - _viewStartMs;

    if (elapsed < current.durationMs)
    {
        return;
    }

    current.view->onExit(nowMs);

    const uint8_t nextIndex =
        (_activeViewIndex + 1) % _viewCount;

    activateView(nextIndex, nowMs);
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
         i++)
    {
        if (pixels[i] != _previousFrame[i])
        {
            return true;
        }
    }

    return false;
}

void DisplayEngine::saveFrame()
{
    const MatrixColor* pixels =
        _frameBuffer.data();

    for (uint16_t i = 0;
         i < FrameBuffer::PixelCount;
         i++)
    {
        _previousFrame[i] = pixels[i];
    }

    _previousBrightness = _driver.getBrightness();    
    _previousFrameValid = true;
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

// --------------------------------------------------
// Main rendering task
// --------------------------------------------------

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
        static_cast<unsigned>(_viewCount)
    );

    _brightnessController.setImmediate(
        _driver.getBrightness()
    );
    
    activateView(0, monotonicMs());

    TickType_t lastWakeTime =
        xTaskGetTickCount();

    // Fractional tick accumulator.
    uint32_t tickRemainder = 0;

    uint32_t renderedFrames = 0;
    uint32_t transmittedFrames = 0;

    uint64_t statsStartMs =
        monotonicMs();

    for (;;)
    {
        _eventDispatcher.dispatchPending();
        
        const uint64_t nowMs =
            monotonicMs();

        // Process the latest brightness request.

        const uint8_t targetBrightness =
            _targetBrightness.load(
                std::memory_order_relaxed
            );

        _brightnessController.setTarget(
            targetBrightness,
            nowMs,
            BoardConfig::LED_BRIGHTNESS_TRANSITION_MS
        );

        _brightnessController.update(nowMs);

        const uint8_t currentBrightness =
            _brightnessController.getCurrent();

        _driver.setBrightness(currentBrightness);            

        // Change active view if required.
        updateActiveView(nowMs);

        // Start with an empty logical framebuffer.
        _graphics.clear();

        // Render active view.
        _views[_activeViewIndex].view->render(
            _graphics,
            nowMs
        );

        renderedFrames++;

        // Transmit changed frames and periodically refresh static frames.
        const bool refreshRequired =
            BoardConfig::LED_FRAME_REFRESH_INTERVAL_MS > 0 &&
            (nowMs - _lastTransmissionMs >=
                BoardConfig::LED_FRAME_REFRESH_INTERVAL_MS);

        if (frameChanged() || refreshRequired)
        {
            _driver.show(_frameBuffer);

            saveFrame();

            _lastTransmissionMs = monotonicMs();

            transmittedFrames++;
        }

        // Periodic diagnostic statistics.
        const uint64_t statsElapsed =
            nowMs - statsStartMs;

        if (statsElapsed >= 10000ULL)
        {
            const float fps =
                renderedFrames * 1000.0f /
                statsElapsed;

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
                "current: %u, "
                "effective: %u, "
                "requested: %lu mA, "
                "estimated: %lu mA, "
                "limited: %s\r\n",

                static_cast<unsigned>(
                    _brightnessController.getTarget()
                ),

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
