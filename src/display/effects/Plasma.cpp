#include "EffectMath.h"

void EffectRegistry::plasma(FrameBuffer& buffer, const BackgroundAnimationConfig& config, uint64_t elapsedMs)
{
    using EffectMath::smoothWave;
    const auto phase = EffectMath::phase512(elapsedMs, EffectMath::period(config.speed, 15000, 3000));
    for (int y = 0; y < FrameBuffer::Height; ++y)
    {
        const auto vertical = smoothWave(y * 65 - 2 * phase);
        for (int x = 0; x < FrameBuffer::Width; ++x)
        {
            const auto horizontal = smoothWave(x * 29 + phase);
            const auto cross = smoothWave(x * 37 + y * 53 + 3 * phase + vertical);
            buffer.setPixel(x, y, EffectMath::paint(config, (horizontal + vertical + cross + 1) / 3));
        }
    }
}
