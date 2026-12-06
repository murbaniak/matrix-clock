#pragma once

#include <cstdint>

struct IndoorTemperatureMeasurement
{
    uint64_t monotonicMs = 0;
    float celsius = 0;
    bool valid = false;
    bool available = false;
    bool stale = false;
};
