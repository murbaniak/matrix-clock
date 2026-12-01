#pragma once

#include <cstdint>

struct AmbientLightConfig
{
    bool enabled = true;

    uint32_t pollIntervalMs = 500;

    uint32_t smoothingTimeMs = 3000;

    uint32_t unavailableTimeoutMs = 10000;
};