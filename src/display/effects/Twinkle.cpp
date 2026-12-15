#include "EffectMath.h"

namespace
{
    uint32_t mix(uint32_t value)
    {
        value ^= value >> 16;
        value *= 0x7feb352dU;
        value ^= value >> 15;
        value *= 0x846ca68bU;
        return value ^ (value >> 16);
    }
}

void EffectRegistry::twinkle(FrameBuffer& buffer, const BackgroundAnimationConfig& config, uint64_t elapsedMs)
{
    const auto cycle = EffectMath::period(config.speed, 6000, 800);
    const auto baseCycle = static_cast<uint32_t>(elapsedMs / cycle);
    const auto basePhase = static_cast<uint32_t>(elapsedMs % cycle);
    buffer.clear(config.secondaryColor.scaled(config.brightness));
    for (int y = 0; y < FrameBuffer::Height; ++y)
        for (int x = 0; x < FrameBuffer::Width; ++x)
        {
            const auto pixel = mix(1 + y * FrameBuffer::Width + x);
            const auto shifted = basePhase + pixel % cycle;
            const auto lifecycle = baseCycle + (shifted >= cycle);
            const auto pattern = mix(pixel ^ lifecycle);
            if ((pattern & 3U) != 0)
                continue;
            // The envelope returns to the background before the activation pattern changes.
            const auto phase = (shifted % cycle) * 512 / cycle;
            buffer.setPixel(x, y, EffectMath::paint(config, 255 - EffectMath::smoothWave(phase)));
        }
}
