#pragma once

#include "../display/effects/EffectMath.h"
#include <initializer_list>

namespace BackgroundEffectsTest
{
    inline bool run()
    {
        const char* ids[] = {"checkerboard", "waves", "colorCycle", "diagonalStripes",
                             "breathing", "horizontalGradient", "verticalGradient",
                             "ripple", "twinkle", "plasma"};
        constexpr uint32_t slow[] = {12000, 15000, 10000, 8000, 6000, 15000};
        constexpr uint32_t fast[] = {2000, 2000, 2000, 1500, 800, 3000};
        if (EffectRegistry::Count != sizeof(ids) / sizeof(ids[0]) ||
            EffectRegistry::find("unknown") || EffectRegistry::find(static_cast<BackgroundEffect>(10)))
            return false;

        FrameBuffer first, second;
        BackgroundAnimationConfig config;
        config.primaryColor = {255, 0, 0, 0};
        config.secondaryColor = {0, 255, 0, 255};
        const auto equal = [&] {
            return std::memcmp(first.data(), second.data(), sizeof(MatrixColor) * FrameBuffer::PixelCount) == 0;
        };
        for (size_t id = 0; id < EffectRegistry::Count; ++id)
        {
            const auto* effect = EffectRegistry::find(static_cast<BackgroundEffect>(id));
            if (!effect || EffectRegistry::find(ids[id]) != effect)
                return false;
            if (id < 4)
                continue;
            for (uint16_t speed = 2; speed <= 100; ++speed)
                if (EffectMath::period(speed, slow[id - 4], fast[id - 4]) >=
                    EffectMath::period(speed - 1, slow[id - 4], fast[id - 4]))
                    return false;
            for (const uint16_t speed : {1, 100})
            {
                config.speed = speed;
                config.brightness = 255;
                const uint32_t cycle = speed == 1 ? slow[id - 4] : fast[id - 4];
                bool mixed = false;
                for (uint32_t phase = 0; phase < cycle; phase += cycle / 16)
                {
                    effect->render(first, config, phase);
                    for (size_t pixel = 0; pixel < FrameBuffer::PixelCount; ++pixel)
                    {
                        const auto colour = first.data()[pixel];
                        if (colour.w != colour.g || colour.b != 0)
                            return false;
                        mixed |= colour.r && colour.w;
                    }
                }
                if (!mixed)
                    return false;
                effect->render(first, config, 0);
                effect->render(second, config, cycle / 3);
                if (equal())
                    return false;
                if (id != 8) // Twinkle repeats the phase, with a new activation pattern.
                {
                    effect->render(second, config, cycle);
                    if (!equal())
                        return false;
                }
                constexpr uint64_t Late = UINT64_MAX - 1024;
                effect->render(first, config, Late);
                effect->render(second, config, Late);
                if (!equal())
                    return false;
                config.brightness = 0;
                effect->render(first, config, Late);
                second.clear();
                if (!equal())
                    return false;
            }
        }

        config.brightness = 255;
        EffectRegistry::horizontalGradient(first, config, 500);
        EffectRegistry::verticalGradient(second, config, 500);
        if (first.getPixel(7, 0).r <= first.getPixel(0, 0).r ||
            second.getPixel(0, 2).r <= second.getPixel(0, 0).r)
            return false;
        for (int y = 0; y < FrameBuffer::Height; ++y)
            for (int x = 0; x < FrameBuffer::Width; ++x)
                if (first.getPixel(x, y) != first.getPixel(x, 0) ||
                    second.getPixel(x, y) != second.getPixel(0, y))
                    return false;

        EffectRegistry::ripple(first, config, 357);
        for (int y = 0; y < FrameBuffer::Height; ++y)
            for (int x = 0; x < FrameBuffer::Width; ++x)
                if (first.getPixel(x, y) != first.getPixel(FrameBuffer::Width - 1 - x, y) ||
                    first.getPixel(x, y) != first.getPixel(x, FrameBuffer::Height - 1 - y))
                    return false;

        // At maximum speed a pixel lifecycle may roll over at any frame here.
        EffectRegistry::twinkle(first, config, 0);
        for (uint32_t now = 1; now <= 1600; ++now)
        {
            EffectRegistry::twinkle(second, config, now);
            for (size_t pixel = 0; pixel < FrameBuffer::PixelCount; ++pixel)
            {
                const int delta = first.data()[pixel].r - second.data()[pixel].r;
                if (delta < -3 || delta > 3)
                    return false;
            }
            first = second;
        }
        return true;
    }
}
