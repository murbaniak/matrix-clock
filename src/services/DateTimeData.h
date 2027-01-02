#pragma once

#include <cstdint>

struct DateTimeData
{
    int64_t utcTimestamp;

    uint64_t monotonicMs;

    uint16_t year;

    uint8_t month;
    uint8_t day;

    uint8_t hour;
    uint8_t minute;
    uint8_t second;

    uint8_t dayOfWeek;

    bool valid;
    bool synchronized;
};
