#pragma once

#include <cstdint>

struct AmbientLightConfig
{
    static constexpr uint32_t ConversionTimeMs = 180;

    bool enabled = true;
    uint32_t sampleIntervalMs = 500;
    uint32_t retryIntervalMs = 5000;
    uint32_t staleTimeoutMs = 3000;
    uint8_t failureThreshold = 3;

    bool operator==(const AmbientLightConfig& other) const
    {
        return enabled == other.enabled && sampleIntervalMs == other.sampleIntervalMs &&
               retryIntervalMs == other.retryIntervalMs && staleTimeoutMs == other.staleTimeoutMs &&
               failureThreshold == other.failureThreshold;
    }
};
