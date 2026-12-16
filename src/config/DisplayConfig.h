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

enum class PressureUnit : uint8_t { HPa, InHg };

struct DisplayConfig
{
    uint32_t manualViewTimeoutMs = 5000;

    PressureUnit pressureUnit = PressureUnit::HPa;
    TemperatureUnit temperatureUnit = TemperatureUnit::Celsius;

    bool use24HourFormat = true;
    DateFormat dateFormat = DateFormat::DayMonth;

    BrightnessConfig brightness;
    GlobalAppearanceConfig appearance;

    DisplayOverlaysConfig overlays;

    DisplaySequenceConfig sequence;

    ViewsConfig views;
};
