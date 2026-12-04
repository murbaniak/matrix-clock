#pragma once

#include "ViewMode.h"

#include <cstdint>
#include "ViewAppearanceConfig.h"

enum class DateFormat : uint8_t
{
    DayMonth,
    MonthDay
};

struct DateViewConfig
{
    ViewAppearanceConfig appearance;

    DateFormat format = DateFormat::DayMonth;
    ViewMode mode = ViewMode::Auto;
};