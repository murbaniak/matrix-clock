#pragma once

#include <cstdint>
#include "ConfigurationLimits.h"
#include "ViewAppearanceConfig.h"

struct ScrollingTextViewConfig
{
    char text[
        ConfigurationLimits::MaxScrollingTextLength + 1
    ] = "MATRIX CLOCK";

    ViewAppearanceConfig appearance{MatrixColors::Green};

    uint16_t pixelsPerSecond = 15;
};