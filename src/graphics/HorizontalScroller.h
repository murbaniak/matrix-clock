#pragma once

#include <array>
#include "../config/ConfigurationLimits.h"
#include "../config/ContentPresentationConfig.h"
#include "Font5x7.h"

struct ContentPosition
{
    int32_t x;
    int32_t repeatDistance = 0;
};

class LoopCoverage
{
public:
    static constexpr int32_t MaxColumns = ConfigurationLimits::MaxScrollingTextLength *
        (Font5x7::MaxGlyphWidth + Font5x7::GlyphSpacing) - Font5x7::GlyphSpacing;

private:
    friend class HorizontalScroller;

    void reset(int32_t width);
    void cover(int32_t begin, int32_t end, int32_t width);

    std::array<uint8_t, (MaxColumns + 7) / 8> _columns{};
    uint16_t _remaining = 0;
};

class HorizontalScroller
{
public:
    void activate(uint64_t nowMs, bool trackCompletion = false);
    void beginPresentationFrame() { _frame = {}; }
    void setVisibleColumns(int32_t left, int32_t right);
    void framePresented(uint64_t nowMs, LoopCoverage* coverage = nullptr);
    bool presentationComplete() const { return _complete; }
    void delay(uint64_t durationMs)
    {
        _startMs += durationMs;
        if (_endpointPresented)
            _endpointMs += durationMs;
    }
    ContentPosition position(int32_t width, int16_t viewportWidth, uint64_t contentKey,
                             const ContentPresentationConfig& config, uint64_t nowMs);

private:
    enum class Sample : uint8_t { Static, Waiting, Endpoint, Loop };
    struct PresentationFrame
    {
        Sample sample = Sample::Static;
        int32_t offset = 0;
        int32_t left = 0;
        int32_t right = 0;
        int32_t repeatDistance = 0;
    };

    ContentPresentationConfig _config;
    PresentationFrame _frame;
    uint64_t _endpointMs = 0;
    bool _resetLoopCoverage = true;
    bool _trackCompletion = false;
    bool _complete = false;
    bool _endpointPresented = false;
    uint64_t _startMs = 0;
    uint64_t _contentKey = 0;
    int32_t _width = 0;
    int16_t _viewportWidth = 0;
    bool _initialized = false;
    bool _activated = false;
};
