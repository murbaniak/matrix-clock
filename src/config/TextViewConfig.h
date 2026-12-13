#pragma once

#include "ViewMode.h"
#include "ViewDurationConfig.h"

#include <cstdint>
#include "ConfigurationLimits.h"
#include "ViewAppearanceConfig.h"

struct TextViewConfig
{
    char text[
        ConfigurationLimits::MaxTextLength + 1
    ] = "MATRIX CLOCK";

    ViewAppearanceConfig appearance{MatrixColors::Green};
    ViewMode mode = ViewMode::Auto;
    ViewDurationConfig duration{ViewDurationPolicy::Extended};
};