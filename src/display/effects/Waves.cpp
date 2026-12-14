#include "EffectMath.h"

void EffectRegistry::waves(FrameBuffer& buffer, const BackgroundAnimationConfig& config, uint64_t elapsedMs)
{
    const auto period = EffectMath::period(config.speed, 5500, 1000);
    const auto phase = static_cast<uint32_t>(elapsedMs % period) * 510 / period;
    for (int x = 0; x < FrameBuffer::Width; ++x)
    {
        const auto color = EffectMath::blend(config.primaryColor, config.secondaryColor,
            EffectMath::triangle(phase + x * 510 / 12)).scaled(config.brightness);
        for (int y = 0; y < FrameBuffer::Height; ++y)
            buffer.setPixel(x, y, color);
    }
}
