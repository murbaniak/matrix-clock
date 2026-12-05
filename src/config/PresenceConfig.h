#pragma once

#include <cstdint>

enum class PresenceInactiveMode : uint8_t { Dimmed, Off };

struct PresenceConfig
{
    bool enabled = true;
    uint32_t retryIntervalMs = 5000;
    uint32_t staleTimeoutMs = 3000;
    uint8_t failureThreshold = 3;
    uint32_t inactivityTimeoutMs = 300000;
    PresenceInactiveMode inactiveMode = PresenceInactiveMode::Dimmed;
    uint8_t dimBrightnessPercent = 10;
};
