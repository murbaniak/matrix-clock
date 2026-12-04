#pragma once

#include <cstdint>

inline uint8_t clockHour(uint8_t hour, bool use24HourFormat)
{
    if (use24HourFormat)
        return hour;
    const uint8_t reduced = hour % 12;
    return reduced ? reduced : 12;
}
