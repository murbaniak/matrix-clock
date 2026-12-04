#pragma once

#include "../config/ViewAppearanceConfig.h"
#include "../graphics/Graphics.h"

class TemporaryOverlay
{
public:
    bool show(Graphics& graphics, const ContentRun* runs, size_t count,
              const ViewAppearanceConfig& appearance, uint32_t durationMs, uint64_t nowMs);
    bool active() const { return _active; }
    bool expired(uint64_t nowMs) const { return _active && !_firstRenderPending && _endpointRendered && nowMs - _updatedAt >= _durationMs; }
    uint64_t dismiss(uint64_t nowMs);
    void render(Graphics& graphics, uint64_t nowMs);

private:
    static constexpr size_t MaxRuns = 4;
    static constexpr size_t MaxTextBytes = 32;
    char _text[MaxRuns][MaxTextBytes]{};
    ContentRun _runs[MaxRuns]{};
    size_t _count = 0;
    HorizontalScroller _scroller;
    ViewAppearanceConfig _appearance;
    bool _active = false;
    bool _firstRenderPending = false;
    uint64_t _startedAt = 0;
    uint64_t _updatedAt = 0;
    uint64_t _durationMs = 0;
    uint64_t _endpointMs = 0;
    bool _endpointRendered = false;
};
