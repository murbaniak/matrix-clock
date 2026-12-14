#include "EffectMath.h"

void EffectRegistry::colorCycle(FrameBuffer& buffer, const BackgroundAnimationConfig& config, uint64_t elapsedMs)
{
    const auto period = EffectMath::period(config.speed, 12000, 2400);
    const auto phase = static_cast<uint32_t>(elapsedMs % period) * 510 / period;
    buffer.clear(EffectMath::blend(config.primaryColor, config.secondaryColor,
                                  EffectMath::triangle(phase)).scaled(config.brightness));
}
