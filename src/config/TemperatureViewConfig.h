#pragma once

#include "ViewMode.h"
#include "ViewDurationConfig.h"

#include <cstdint>
#include "ViewAppearanceConfig.h"

enum class TemperatureUnit : uint8_t
{
    Celsius,
    Fahrenheit
};

struct TemperatureViewConfig
{
    ViewAppearanceConfig appearance;

    TemperatureUnit unit = TemperatureUnit::Celsius;

    bool showIcon = true;
    ViewMode mode = ViewMode::Auto;
    ViewDurationConfig duration{};
};