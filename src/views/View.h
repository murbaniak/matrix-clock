
#pragma once

#include <cstdint>

#include "../graphics/Graphics.h"
#include "../config/ViewAppearanceConfig.h"
#include "../config/ViewMode.h"

class View
{
public:
    virtual ~View() = default;

    virtual const char* name() const = 0;
    ViewMode mode() const { return _mode; }
    void setMode(ViewMode mode) { _mode = mode; }
    virtual bool modalExpired(uint64_t) const { return false; }

    MatrixColor backgroundColor() const
    {
        const auto* config = appearance();
        return config ? config->backgroundColor.scaled(config->backgroundBrightness)
                      : MatrixColors::Black;
    }

    virtual void onEnter(uint64_t nowMs)
    {
        _scroller.activate(nowMs);
    }

    void resumeAfterPause(uint64_t pausedMs) { _scroller.delay(pausedMs); }

    virtual void onExit(uint64_t nowMs)
    {
    }

    virtual void render(
        Graphics& graphics,
        uint64_t nowMs
    ) = 0;

private:
    ViewMode _mode = ViewMode::Auto;

protected:
    HorizontalScroller _scroller;

    virtual const ViewAppearanceConfig* appearance() const { return nullptr; }

    void drawContent(Graphics& graphics, const char* text, int16_t y, uint64_t nowMs)
    {
        const ContentRun run{ text, foregroundColor() };
        const auto* config = appearance();
        graphics.drawContent(0, FrameBuffer::Width, y, &run, 1, _scroller,
                             config ? config->presentation : ContentPresentationConfig{}, nowMs);
    }

    MatrixColor foregroundColor() const
    {
        const auto* config = appearance();
        return config ? config->foregroundColor.scaled(config->foregroundBrightness)
                      : MatrixColors::White;
    }
};
