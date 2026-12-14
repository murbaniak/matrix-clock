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

    bool use24HourFormat = true;
    DateFormat dateFormat = DateFormat::DayMonth;

    BrightnessConfig brightness;
    GlobalAppearanceConfig appearance;

    DisplayOverlaysConfig overlays;

    DisplaySequenceConfig sequence;

    ViewsConfig views;
};
