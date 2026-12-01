#pragma once

#include <cstdint>
#include "ConfigurationLimits.h"

struct WiFiConfig
{
    bool enabled = false;

    char ssid[ConfigurationLimits::MaxSsidLength + 1]{};

    uint8_t channel = 0;

    uint32_t connectionTimeoutMs = 15000;
    uint32_t reconnectDelayMs = 5000;
    uint32_t pollIntervalMs = 250;
};