#pragma once

#include "ViewMode.h"
#include "ViewDurationConfig.h"

#include "ViewAppearanceConfig.h"

struct TimeViewConfig
{
    ViewAppearanceConfig appearance;


    bool blinkColon = true;
    ViewMode mode = ViewMode::Auto;
    ViewDurationConfig duration{};
};