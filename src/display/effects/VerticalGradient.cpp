#include "EffectMath.h"

void EffectRegistry::verticalGradient(FrameBuffer& buffer, const BackgroundAnimationConfig& config, uint64_t elapsedMs)
{
    const auto phase = EffectMath::phase512(elapsedMs, EffectMath::period(config.speed, 10000, 2000));
    for (int y = 0; y < FrameBuffer::Height; ++y)
    {
        const auto colour = EffectMath::paint(config, EffectMath::smoothWave(y * 512 / FrameBuffer::Height - phase));
        for (int x = 0; x < FrameBuffer::Width; ++x)
            buffer.setPixel(x, y, colour);
    }
}
