#include "EffectMath.h"

void EffectRegistry::checkerboard(FrameBuffer& buffer, const BackgroundAnimationConfig& config, uint64_t elapsedMs)
{
    constexpr int Block = 3;
    const MatrixColor colors[] = {config.primaryColor.scaled(config.brightness), config.secondaryColor.scaled(config.brightness)};
    const auto shift = static_cast<int>(elapsedMs / EffectMath::period(config.speed, 700, 90) % (2 * Block));
    for (int y = 0; y < FrameBuffer::Height; ++y)
        for (int x = 0; x < FrameBuffer::Width; ++x)
            buffer.setPixel(x, y, colors[((x + shift) / Block + y / Block) % 2]);
}
