#pragma once

#include <cstdint>

enum class PresenceInactiveMode : uint8_t { Dimmed, Off };

struct PresenceConfig
{
    static constexpr uint32_t MinInactivityTimeoutMs = 30000;
    static constexpr uint32_t MaxInactivityTimeoutMs = 1800000;
    static constexpr uint8_t MinDimBrightnessPercent = 5;
    static constexpr uint8_t MaxDimBrightnessPercent = 100;
    static constexpr uint32_t DefaultInactivityTimeoutMs = 300000;
    bool enabled = true;
    uint32_t retryIntervalMs = 5000;
    uint32_t staleTimeoutMs = 3000;
    uint8_t failureThreshold = 3;
    uint32_t inactivityTimeoutMs = DefaultInactivityTimeoutMs;
    PresenceInactiveMode inactiveMode = PresenceInactiveMode::Dimmed;
    uint8_t dimBrightnessPercent = 10;
};
