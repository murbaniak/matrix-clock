#pragma once

#include <cstdint>
#include "../graphics/MatrixColor.h"

enum class TemperatureUnit : uint8_t
{
    Celsius,
    Fahrenheit
};

struct TemperatureViewConfig
{
    MatrixColor color = MatrixColors::White;

    TemperatureUnit unit = TemperatureUnit::Celsius;

    bool showIcon = true;
};