
#pragma once

#include <cstdint>

#include "../graphics/Graphics.h"
#include "../config/ViewAppearanceConfig.h"
#include "../config/ViewMode.h"
#include "../config/ViewDurationConfig.h"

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
        if (_globalAppearance && (_globalAppearance->backgroundEnabled || _inheritBackground))
            return _globalAppearance->solid.effectiveColor();
        const auto* config = appearance();
        return config ? config->effectiveBackground()
                      : MatrixColors::Black;
    }

    void useGlobalAppearance(const GlobalAppearanceConfig& global, const NormalViewAppearanceConfig& local)
    {
        _globalAppearance = &global;
        _inheritForeground = local.globalForeground;
        _inheritBackground = local.globalBackground;
    }

    virtual void onEnter(uint64_t nowMs)
    {
        _scroller.activate(nowMs, true);
    }

    void renderFrame(Graphics& graphics, uint64_t nowMs, LoopCoverage* coverage = nullptr)
    {
        _scroller.beginPresentationFrame();
        render(graphics, nowMs);
        _scroller.framePresented(nowMs, coverage);
    }

    bool presentationComplete() const { return _scroller.presentationComplete(); }

    bool durationElapsed(uint64_t visibleMs, uint32_t baseMs) const
    {
        return durationConfig().elapsed(visibleMs, baseMs, presentationComplete());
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
    const GlobalAppearanceConfig* _globalAppearance = nullptr;
    bool _inheritForeground = false;
    bool _inheritBackground = false;

protected:
    HorizontalScroller _scroller;

    virtual const ViewDurationConfig& durationConfig() const
    {
        static constexpr ViewDurationConfig Timed{};
        return Timed;
    }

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
        if (_globalAppearance && (_globalAppearance->foregroundEnabled || _inheritForeground))
            return _globalAppearance->foreground.effectiveColor();
        const auto* config = appearance();
        return config ? config->effectiveForeground()
                      : MatrixColors::White;
    }
};
