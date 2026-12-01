#pragma once

#include <cstdint>

enum class DateTimeMode : uint8_t
{
    Simulated,
    Ntp
};

struct DateTimeRuntimeConfig
{
    DateTimeMode mode = DateTimeMode::Ntp;

    int64_t initialUtcTimestamp = 1798761595LL;
};