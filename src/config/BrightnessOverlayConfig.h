#pragma once

#include "ViewAppearanceConfig.h"

struct BrightnessOverlayConfig
{
    uint32_t durationMs = 3000;
    ViewAppearanceConfig appearance = ViewAppearanceConfig::overlay(MatrixColors::White);
};
