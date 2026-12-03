#pragma once

#include <cstdint>

enum class WeatherProviderType : uint8_t
{
    OpenMeteo
};

struct WeatherConfig
{
    bool enabled = true;
    WeatherProviderType provider = WeatherProviderType::OpenMeteo;
    uint32_t updateIntervalMs = 900000;
    uint32_t retryIntervalMs = 60000;
    uint32_t requestTimeoutMs = 10000;
    uint32_t staleTimeoutMs = 3600000;
};
