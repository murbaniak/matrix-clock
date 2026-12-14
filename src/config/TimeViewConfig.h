#pragma once

#include "ViewMode.h"
#include "ViewDurationConfig.h"

#include "ViewAppearanceConfig.h"

struct TimeViewConfig
{
    NormalViewAppearanceConfig appearance;


    bool blinkColon = true;
    ViewMode mode = ViewMode::Auto;
    ViewDurationConfig duration{};
};