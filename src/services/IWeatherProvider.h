#pragma once

#include "FetchResult.h"
#include "WeatherData.h"
#include "../config/LocationConfig.h"

class IWeatherProvider
{
public:
    virtual ~IWeatherProvider() = default;
    virtual FetchResult fetchCurrent(
        const LocationConfig& location, uint32_t timeoutMs, WeatherData& data) = 0;
};
