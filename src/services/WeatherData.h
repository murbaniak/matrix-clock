#pragma once

#include "../events/Event.h"
#include <cmath>

enum class PressureTrend : uint8_t { Unknown, Rising, Falling, Stable };

enum class WeatherCondition : uint8_t
{
    Unknown, Clear, MainlyClear, PartlyCloudy, Overcast, Fog, Drizzle,
    Rain, FreezingRain, Snow, RainShowers, SnowShowers, Thunderstorm
};

enum class WeatherStatus : uint8_t
{
    Unavailable, Valid, Stale
};

struct WeatherData
{
    int64_t observedUtc = 0;
    uint64_t receivedMs = 0;
    float temperatureCelsius = NAN;
    float apparentCelsius = 0;
    float humidityPercent = NAN;
    float pressureHpa = NAN;
    PressureTrend trend = PressureTrend::Unknown;
    float windKmh = 0;
    WeatherCondition condition = WeatherCondition::Unknown;
    WeatherStatus status = WeatherStatus::Unavailable;
    bool isDay = false;
    uint32_t configurationEpoch = 0;
    uint32_t freshnessMs = 0; // Remaining provider lifetime at receivedMs.
};

static_assert(std::is_trivially_copyable<WeatherData>::value);
static_assert(sizeof(WeatherData) <= Event::MaxPayloadSize);
