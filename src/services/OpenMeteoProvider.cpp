#include "OpenMeteoProvider.h"
#include "HttpsJson.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>

namespace
{
    WeatherCondition normalizeCondition(int code)
    {
        using C = WeatherCondition;
        switch (code)
        {
            case 0: return C::Clear;
            case 1: return C::MainlyClear;
            case 2: return C::PartlyCloudy;
            case 3: return C::Overcast;
            case 45: case 48: return C::Fog;
            case 51: case 53: case 55: case 56: case 57: return C::Drizzle;
            case 61: case 63: case 65: return C::Rain;
            case 66: case 67: return C::FreezingRain;
            case 71: case 73: case 75: case 77: return C::Snow;
            case 80: case 81: case 82: return C::RainShowers;
            case 85: case 86: return C::SnowShowers;
            case 95: case 96: case 99: return C::Thunderstorm;
            default: return C::Unknown;
        }
    }

    bool hasUnit(JsonObjectConst units, const char* field, const char* expected)
    {
        const JsonString unit = units[field].as<JsonString>();
        const auto length = std::strlen(expected);
        return unit && unit.size() == length && std::memcmp(unit.c_str(), expected, length) == 0;
    }

    bool readNumber(JsonVariantConst value, float minimum, float maximum, float& output)
    {
        if (!value.is<double>() || value.is<bool>())
            return false;
        const double number = value.as<double>();
        if (!std::isfinite(number) || number < minimum || number > maximum)
            return false;
        output = static_cast<float>(number);
        return true;
    }
}

bool OpenMeteoProvider::parseCurrent(JsonVariantConst root, int64_t nowUtc, WeatherData& data)
{
    const auto units = root["current_units"].as<JsonObjectConst>();
    const auto current = root["current"].as<JsonObjectConst>();
    if (!root["utc_offset_seconds"].is<int>() || root["utc_offset_seconds"].as<int>() != 0 ||
        !hasUnit(units, "time", "unixtime") ||
        !hasUnit(units, "temperature_2m", "\xC2\xB0" "C") ||
        !hasUnit(units, "apparent_temperature", "\xC2\xB0" "C") ||
        !hasUnit(units, "relative_humidity_2m", "%") ||
        !hasUnit(units, "wind_speed_10m", "km/h") ||
        !hasUnit(units, "weather_code", "wmo code") ||
        !current["time"].is<int64_t>() ||
        !current["weather_code"].is<int>() ||
        !current["is_day"].is<int>())
        return false;

    WeatherData candidate;
    candidate.observedUtc = current["time"].as<int64_t>();
    const auto day = current["is_day"].as<int>();
    if (candidate.observedUtc < nowUtc - 172800 || candidate.observedUtc > nowUtc + 900 ||
        (day != 0 && day != 1) ||
        !readNumber(current["temperature_2m"], -200, 200, candidate.temperatureCelsius) ||
        !readNumber(current["apparent_temperature"], -200, 200, candidate.apparentCelsius) ||
        !readNumber(current["relative_humidity_2m"], 0, 100, candidate.humidityPercent) ||
        !readNumber(current["wind_speed_10m"], 0, 2000, candidate.windKmh))
        return false;

    candidate.isDay = day == 1;
    candidate.condition = normalizeCondition(current["weather_code"].as<int>());
    data = candidate;
    return true;
}

FetchResult OpenMeteoProvider::fetchCurrent(
    const LocationConfig& location, uint32_t timeoutMs, WeatherData& data)
{
    if (!location.resolved || !validCoordinates(location.latitude, location.longitude))
        return {FetchStatus::InvalidResponse};

    char url[320];
    std::snprintf(url, sizeof(url),
        "https://api.open-meteo.com/v1/forecast?latitude=%.8f&longitude=%.8f"
        "&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,is_day,wind_speed_10m"
        "&temperature_unit=celsius&wind_speed_unit=kmh&timeformat=unixtime&timezone=GMT",
        location.latitude, location.longitude);

    JsonDocument response;
    const auto result = fetchOpenMeteoJson(url, timeoutMs, response);
    if (result.status != FetchStatus::Success)
        return result;
    return {parseCurrent(response.as<JsonVariantConst>(), time(nullptr), data)
        ? FetchStatus::Success : FetchStatus::InvalidResponse};
}
