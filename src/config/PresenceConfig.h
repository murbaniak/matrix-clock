#pragma once

#include <cstdint>

struct PresenceConfig
{
    bool enabled = true;

    uint32_t pollIntervalMs = 100;

    uint16_t sensorAbsenceTimeoutSeconds = 5;

    uint32_t unavailableTimeoutMs = 3000;
};