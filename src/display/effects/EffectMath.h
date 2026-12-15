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

    // One cycle occupies 512 phase steps. Reduce elapsed time before multiplying.
    inline uint32_t phase512(uint64_t elapsedMs, uint32_t cycleMs)
    {
        return static_cast<uint32_t>(elapsedMs % cycleMs) * 512 / cycleMs;
    }

    inline uint8_t smoothWave(uint32_t phase)
    {
        phase %= 512;
        const uint32_t t = phase < 256 ? phase : 512 - phase;
        // Smoothstep of the triangle, with zero slope at both turnaround points.
        return static_cast<uint8_t>((t * t * (768 - 2 * t) * 255 + (1U << 23)) >> 24);
    }

    inline MatrixColor paint(const BackgroundAnimationConfig& config, uint8_t weight)
    {
        return blend(config.primaryColor, config.secondaryColor, weight).scaled(config.brightness);
    }
}
