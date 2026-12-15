#include "EffectMath.h"

void EffectRegistry::breathing(FrameBuffer& buffer, const BackgroundAnimationConfig& config, uint64_t elapsedMs)
{
    const auto cycle = EffectMath::period(config.speed, 12000, 2000);
    const auto phase = EffectMath::phase512(elapsedMs, cycle);
    const auto envelope = EffectMath::smoothWave(phase);
    const auto colour = EffectMath::blend(config.primaryColor, config.secondaryColor,
                                          EffectMath::smoothWave(phase + 128));
    buffer.clear(colour.scaled(config.brightness).scaled(envelope));
}
