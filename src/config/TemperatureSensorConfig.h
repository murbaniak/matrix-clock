#pragma once

#include <cstdint>

struct TemperatureSensorConfig
{
    static constexpr uint32_t ConversionTimeMs = 250;
    bool enabled = true;
    uint32_t sampleIntervalMs = 2000;
    uint32_t retryIntervalMs = 5000;
    uint32_t staleTimeoutMs = 10000;
    uint8_t failureThreshold = 3;
};
