#pragma once

#include <cstdint>

struct AmbientLightMeasurement
{
    uint64_t monotonicMs = 0;
    float lux = 0;
    bool valid = false;
    bool available = false;
    bool stale = false;
};
