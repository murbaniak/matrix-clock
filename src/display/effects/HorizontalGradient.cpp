#include "EffectMath.h"

void EffectRegistry::horizontalGradient(FrameBuffer& buffer, const BackgroundAnimationConfig& config, uint64_t elapsedMs)
{
    const auto phase = EffectMath::phase512(elapsedMs, EffectMath::period(config.speed, 15000, 2000));
    for (int x = 0; x < FrameBuffer::Width; ++x)
    {
        const auto colour = EffectMath::paint(config, EffectMath::smoothWave(x * 512 / FrameBuffer::Width - phase));
        for (int y = 0; y < FrameBuffer::Height; ++y)
            buffer.setPixel(x, y, colour);
    }
}
