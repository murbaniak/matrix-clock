#pragma once

#include "ViewMode.h"
#include "ViewDurationConfig.h"

#include "ViewAppearanceConfig.h"

struct TemperatureViewConfig
{
    NormalViewAppearanceConfig appearance;

    bool showIcon = true;
    ViewMode mode = ViewMode::Auto;
    ViewDurationConfig duration{};
};