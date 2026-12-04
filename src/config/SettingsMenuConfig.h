#pragma once

#include "ViewAppearanceConfig.h"

struct SettingsMenuConfig
{
    uint32_t inactivityTimeoutMs = 60000;
    MatrixColor editingForegroundColor{255, 191, 0, 0};
    ViewAppearanceConfig appearance{
        MatrixColors::Cyan, MatrixColors::Black, 255, 0,
        {ContentAlignment::Center, ContentOverflow::Scroll, ScrollMode::Bounce, 10, 500, 500, 5}
    };
};
