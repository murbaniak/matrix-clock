#pragma once

#include "EffectRegistry.h"

namespace EffectMath
{
    // Period decreases linearly across the supported speed range.
    inline uint32_t period(uint16_t speed, uint32_t slow, uint32_t fast)
    {
        const auto bounded = speed < 1 ? 1 : speed > 100 ? 100 : speed;
        return slow - (slow - fast) * (bounded - 1) / 99;
    }

    inline uint8_t triangle(uint32_t phase)
    {
        phase %= 510;
        return phase <= 255 ? phase : 510 - phase;
    }

    inline MatrixColor blend(MatrixColor first, MatrixColor second, uint8_t weight)
    {
        const auto channel = [weight](uint8_t from, uint8_t to) {
            return static_cast<uint8_t>((from * (255 - weight) + to * weight + 127) / 255);
        };
        return {channel(first.r, second.r), channel(first.g, second.g),
                channel(first.b, second.b), channel(first.w, second.w)};
    }
}
