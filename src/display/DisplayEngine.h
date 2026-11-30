
#pragma once

#include <cstdint>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "../graphics/FrameBuffer.h"
#include "../graphics/Graphics.h"
#include "../views/View.h"

#include "LedMatrixDriver.h"

class DisplayEngine
{
public:
    static constexpr uint8_t MaxViews = 16;

    DisplayEngine(
        FrameBuffer& frameBuffer,
        Graphics& graphics,
        LedMatrixDriver& driver
    );

    DisplayEngine(const DisplayEngine&) = delete;

    DisplayEngine& operator=(
        const DisplayEngine&
    ) = delete;

    bool addView(
        View& view,
        uint32_t durationMs
    );

    bool begin();

private:
    struct ViewEntry
    {
        View* view;
        uint32_t durationMs;
    };

    FrameBuffer& _frameBuffer;
    Graphics& _graphics;
    LedMatrixDriver& _driver;

    ViewEntry _views[MaxViews];

    uint8_t _viewCount;
    uint8_t _activeViewIndex;

    uint64_t _viewStartMs;

    TaskHandle_t _taskHandle;

    MatrixColor _previousFrame[
        FrameBuffer::PixelCount
    ];

    bool _previousFrameValid;

    static void taskEntry(void* parameter);

    void run();

    void activateView(
        uint8_t index,
        uint64_t nowMs
    );

    void updateActiveView(
        uint64_t nowMs
    );

    bool frameChanged() const;

    void saveFrame();

    static uint64_t monotonicMs();
};
