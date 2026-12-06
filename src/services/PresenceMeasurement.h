#pragma once

#include <cstdint>

struct PresenceMeasurement
{
    uint64_t monotonicMs = 0;
    bool moving = false;
    bool stationary = false;
    bool valid = false;
    bool available = false;
    uint32_t transitionGeneration = 0;
    uint64_t absenceStartedMs = 0; // Meaningful only for a valid absent sample.

    bool present() const { return moving || stationary; }
};
