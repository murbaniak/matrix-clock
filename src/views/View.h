
#pragma once

#include <cstdint>

#include "../graphics/Graphics.h"
#include "../config/ViewAppearanceConfig.h"
#include "../config/ViewMode.h"
#include "../config/ViewDurationConfig.h"
#include "../display/BackgroundRenderer.h"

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

    void useGlobalAppearance(const GlobalAppearanceConfig& global, const NormalViewAppearanceConfig& local,
                             const BackgroundTimeline* globalTimeline = nullptr, uint64_t now = 0)
    {
        _globalAppearance = &global;
        _globalTimeline = globalTimeline;
        _localAnimation = local.animation;
        _localType = local.backgroundType;
        _localTimeline.configure(local.animation.effect, now);
        _inheritForeground = local.globalForeground;
        _inheritBackground = local.globalBackground;
    }

    void activateBackground(uint64_t now) { _localTimeline.restart(now); }

    BackgroundFrame backgroundFrame(uint64_t now) const
    {
        const bool global = _globalAppearance && (_globalAppearance->backgroundEnabled || _inheritBackground);
        if (global && _globalTimeline && _globalAppearance->backgroundType == BackgroundType::Animated)
            return {backgroundColor(), &_globalAppearance->animation, _globalTimeline->elapsed(now)};
        if (!global && _localType == BackgroundType::Animated)
            return {backgroundColor(), &_localAnimation, _localTimeline.elapsed(now)};
        return {backgroundColor()};
    }

    void setCompletionPolicy(HorizontalScroller::CompletionPolicy policy)
    {
        _scroller.setCompletionPolicy(policy);
    }

    virtual void onEnter(uint64_t nowMs)
    {
        _scroller.activate(nowMs, true);
    }

    void renderFrame(Graphics& graphics, uint64_t nowMs)
    {
        _scroller.beginPresentationFrame();
        render(graphics, nowMs);
        _scroller.framePresented(nowMs);
    }

    bool presentationComplete() const { return _scroller.presentationComplete(); }
    PresentationStatus presentationStatus() const { return _scroller.presentationStatus(); }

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
    const BackgroundTimeline* _globalTimeline = nullptr;
    BackgroundTimeline _localTimeline;
    BackgroundAnimationConfig _localAnimation;
    BackgroundType _localType = BackgroundType::Solid;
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

    bool usesGlobalForeground() const
    {
        return _globalAppearance && (_globalAppearance->foregroundEnabled || _inheritForeground);
    }

    MatrixColor foregroundColor() const
    {
        if (usesGlobalForeground())
            return _globalAppearance->foreground.effectiveColor();
        const auto* config = appearance();
        return config ? config->effectiveForeground()
                      : MatrixColors::White;
    }
};
