#pragma once

#include "ViewMode.h"
#include "ViewDurationConfig.h"

#include "ViewAppearanceConfig.h"

struct TimeViewConfig
{
    ViewAppearanceConfig appearance;

    bool use24HourFormat = true;

    bool blinkColon = true;
    ViewMode mode = ViewMode::Auto;
    ViewDurationConfig duration{};
};