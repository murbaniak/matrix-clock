#pragma once

#include <cstdint>

struct PresenceMeasurement
{
    uint64_t monotonicMs = 0;
    bool moving = false;
    bool stationary = false;
    bool valid = false;
    bool available = false;

    bool present() const { return moving || stationary; }
};
