#pragma once

#include <cstdint>
#include "../graphics/MatrixColor.h"

enum class DateFormat : uint8_t
{
    DayMonth,
    MonthDay
};

struct DateViewConfig
{
    MatrixColor color = MatrixColors::White;

    DateFormat format = DateFormat::DayMonth;
};