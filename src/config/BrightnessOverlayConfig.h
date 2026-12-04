#pragma once

#include "ViewAppearanceConfig.h"

struct BrightnessOverlayConfig
{
    uint32_t durationMs = 3000;
    ViewAppearanceConfig appearance{
        MatrixColors::White, MatrixColors::Black, 255, 0,
        {ContentAlignment::Center, ContentOverflow::Scroll, ScrollMode::Bounce, 10, 500, 500, 5}
    };
};
