#pragma once

#include "../../config/ViewAppearanceConfig.h"
#include "../../graphics/FrameBuffer.h"
#include <cstring>

namespace EffectRegistry
{
    using Render = void (*)(FrameBuffer&, const BackgroundAnimationConfig&, uint64_t);

    void checkerboard(FrameBuffer&, const BackgroundAnimationConfig&, uint64_t);
    void waves(FrameBuffer&, const BackgroundAnimationConfig&, uint64_t);
    void colorCycle(FrameBuffer&, const BackgroundAnimationConfig&, uint64_t);
    void diagonalStripes(FrameBuffer&, const BackgroundAnimationConfig&, uint64_t);

    struct Descriptor
    {
        const char* id;
        const char* name;
        Render render;
    };

    inline constexpr Descriptor Effects[] = {
        {"checkerboard", "Checkerboard", checkerboard},
        {"waves", "Waves", waves},
        {"colorCycle", "Colour Cycle", colorCycle},
        {"diagonalStripes", "Diagonal Stripes", diagonalStripes}
    };
    inline constexpr size_t Count = sizeof(Effects) / sizeof(Effects[0]);

    inline const Descriptor* find(BackgroundEffect effect)
    {
        const auto index = static_cast<uint8_t>(effect);
        return index < Count ? &Effects[index] : nullptr;
    }

    inline const Descriptor* find(const char* id)
    {
        for (const auto& effect : Effects)
            if (std::strcmp(effect.id, id) == 0)
                return &effect;
        return nullptr;
    }
}
