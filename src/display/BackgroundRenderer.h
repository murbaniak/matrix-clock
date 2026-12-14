#pragma once

#include "../graphics/FrameBuffer.h"
#include "effects/EffectRegistry.h"

struct BackgroundTimeline
{
    void configure(BackgroundEffect effect, uint64_t now)
    {
        if (!_initialized || effect != _effect)
            restart(now);
        _effect = effect;
        _initialized = true;
    }
    void restart(uint64_t now) { _origin = now; }
    uint64_t elapsed(uint64_t now) const { return now >= _origin ? now - _origin : 0; }

private:
    uint64_t _origin = 0;
    BackgroundEffect _effect = BackgroundEffect::Checkerboard;
    bool _initialized = false;
};

struct BackgroundFrame
{
    MatrixColor solid;
    const BackgroundAnimationConfig* animation = nullptr;
    uint64_t elapsedMs = 0;
};

class BackgroundRenderer
{
public:
    static void render(FrameBuffer& buffer, MatrixColor color) { buffer.clear(color); }
    static void render(FrameBuffer& buffer, const BackgroundFrame& frame)
    {
        if (frame.animation)
            if (const auto* effect = EffectRegistry::find(frame.animation->effect))
            {
                effect->render(buffer, *frame.animation, frame.elapsedMs);
                return;
            }
        render(buffer, frame.solid);
    }
};
