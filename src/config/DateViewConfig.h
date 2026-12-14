#pragma once

#include "ViewMode.h"
#include "ViewDurationConfig.h"

#include <cstdint>
#include "ViewAppearanceConfig.h"

enum class DateFormat : uint8_t
{
    DayMonth,
    MonthDay
};

struct DateViewConfig
{
    NormalViewAppearanceConfig appearance;

    ViewMode mode = ViewMode::Auto;
    ViewDurationConfig duration{};
};