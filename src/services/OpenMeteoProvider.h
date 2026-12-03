#pragma once

#include "IWeatherProvider.h"
#include <ArduinoJson.h>

class OpenMeteoProvider final : public IWeatherProvider
{
public:
    FetchResult fetchCurrent(
        const LocationConfig& location, uint32_t timeoutMs, WeatherData& data) override;

    static bool parseCurrent(JsonVariantConst root, int64_t nowUtc, WeatherData& data);
};
