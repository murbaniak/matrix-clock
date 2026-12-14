#include "EffectMath.h"

void EffectRegistry::diagonalStripes(FrameBuffer& buffer, const BackgroundAnimationConfig& config, uint64_t elapsedMs)
{
    constexpr unsigned Stripe = 3;
    const auto period = EffectMath::period(config.speed, 4200, 720);
    const auto phase = static_cast<uint32_t>(elapsedMs % period) * (2 * Stripe * 256) / period;
    const auto primary = config.primaryColor;
    const auto secondary = config.secondaryColor;
    for (int y = 0; y < FrameBuffer::Height; ++y)
        for (int x = 0; x < FrameBuffer::Width; ++x)
        {
            const auto band = ((x + y) * 256 + phase) / (Stripe * 256);
            const auto edge = phase % 256;
            const auto color = band % 2 ? EffectMath::blend(secondary, primary, edge)
                                        : EffectMath::blend(primary, secondary, edge);
            buffer.setPixel(x, y, color.scaled(config.brightness));
        }
}
