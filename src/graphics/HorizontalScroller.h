#pragma once

#include "../config/ContentPresentationConfig.h"

struct ContentPosition
{
    int32_t x;
    int32_t repeatDistance = 0;
};

enum class PresentationStatus : uint8_t { Unevaluated, Static, Scrolling };

class HorizontalScroller
{
public:
    enum class CompletionPolicy : uint8_t { Existing, Temporary };

    void setCompletionPolicy(CompletionPolicy policy) { _completionPolicy = policy; }
    void activate(uint64_t nowMs, bool trackCompletion = false);
    void beginPresentationFrame()
    {
        _frame = {};
        _frameRequiresScrolling = false;
    }
    void framePresented(uint64_t nowMs);
    PresentationStatus presentationStatus() const { return _presentationStatus; }
    bool presentationComplete() const { return _complete; }
    void delay(uint64_t durationMs)
    {
        _startMs += durationMs;
        if (_endpointPresented)
            _endpointMs += durationMs;
    }
    ContentPosition position(int32_t width, int16_t viewportWidth, uint64_t contentKey,
                             const ContentPresentationConfig& config, uint64_t nowMs,
                             bool classifyScrolling = true);

private:
    enum class Sample : uint8_t { Static, Waiting, Endpoint, LoopOrigin, Turnaround };

    ContentPresentationConfig _config;
    Sample _frame = Sample::Static;
    uint64_t _endpointMs = 0;
    bool _trackCompletion = false;
    bool _complete = false;
    bool _endpointPresented = false;
    uint64_t _startMs = 0;
    uint64_t _contentKey = 0;
    int32_t _width = 0;
    int16_t _viewportWidth = 0;
    bool _initialized = false;
    bool _activated = false;
    PresentationStatus _presentationStatus = PresentationStatus::Unevaluated;
    bool _frameRequiresScrolling = false;
    CompletionPolicy _completionPolicy = CompletionPolicy::Existing;
    bool _pingPongReturning = false;
};
