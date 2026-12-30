#pragma once

#include <cstdint>
#include "ConfigurationLimits.h"

enum class AuxAction : uint8_t
{
    None = 0,
    NextView,
    PreviousView,
    SelectView,
    ToggleDisplay,
    ToggleAutomaticCycling,
    ToggleBrightnessMode,
    IncreaseBrightness,
    DecreaseBrightness,
    ToggleBackgroundEffects,
    RefreshWeather,
    Restart,
    LedMatrixTest
};

struct AuxActionAssignment
{
    AuxAction action = AuxAction::None;
    char viewId[ConfigurationLimits::MaxViewIdLength + 1]{};
};

struct AuxButtonConfig
{
    AuxActionAssignment shortPress{};
    AuxActionAssignment longPress{};
    AuxActionAssignment doublePress{};
};
