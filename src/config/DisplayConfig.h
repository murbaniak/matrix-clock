#pragma once

#include "BrightnessConfig.h"
#include "DisplaySequenceConfig.h"
#include "ViewsConfig.h"
#include "BrightnessOverlayConfig.h"
#include "SettingsMenuConfig.h"

struct DisplayConfig
{
    uint32_t manualViewTimeoutMs = 5000;

    BrightnessConfig brightness;

    BrightnessOverlayConfig brightnessOverlay;
    SettingsMenuConfig settingsMenu;


    DisplaySequenceConfig sequence;

    ViewsConfig views;
};