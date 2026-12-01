#pragma once

#include <cstdint>

struct PresenceDimmingConfig
{
    bool enabled = true;

    uint32_t timeoutMs = 60000;

    uint8_t brightnessPercent = 25;
};

struct PresenceSwitchOffConfig
{
    bool enabled = true;

    uint32_t timeoutMs = 300000;
};

struct DisplayPresenceConfig
{
    bool enabled = true;

    PresenceDimmingConfig dimming;

    PresenceSwitchOffConfig switchOff;
};