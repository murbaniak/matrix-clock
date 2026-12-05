#pragma once

#include "BrightnessConfig.h"
#include "DisplaySequenceConfig.h"
#include "ViewsConfig.h"
#include "BrightnessOverlayConfig.h"
#include "SettingsMenuConfig.h"

struct DisplayOverlaysConfig
{
    BrightnessOverlayConfig brightness;
    SettingsMenuConfig settings;
};

struct DisplayConfig
{
    uint32_t manualViewTimeoutMs = 5000;

    BrightnessConfig brightness;

    DisplayOverlaysConfig overlays;

    DisplaySequenceConfig sequence;

    ViewsConfig views;
};