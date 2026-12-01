#pragma once

#include <cstdint>
#include "ConfigurationLimits.h"
#include "../graphics/MatrixColor.h"

struct ScrollingTextViewConfig
{
    char text[
        ConfigurationLimits::MaxScrollingTextLength + 1
    ] = "MATRIX CLOCK";

    MatrixColor color = MatrixColors::Green;

    uint16_t pixelsPerSecond = 15;
};