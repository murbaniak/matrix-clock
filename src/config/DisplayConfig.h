#pragma once

#include "BrightnessConfig.h"
#include "DisplaySequenceConfig.h"
#include "ViewsConfig.h"
#include "TemperatureUnit.h"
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

    TemperatureUnit temperatureUnit = TemperatureUnit::Celsius;

    BrightnessConfig brightness;

    DisplayOverlaysConfig overlays;

    DisplaySequenceConfig sequence;

    ViewsConfig views;
};