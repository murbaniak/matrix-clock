#include "LocationResolver.h"
#include "HttpsJson.h"

#include <cstdio>
#include <cstring>

namespace
{
    constexpr size_t MaxResults = 10;
    constexpr size_t MaxGeocodingBodyBytes = 16384;

    char* encode(const char* input, char* output)
    {
        constexpr char hex[] = "0123456789ABCDEF";
        for (const unsigned char* ch = reinterpret_cast<const unsigned char*>(input); *ch; ++ch)
        {
            if ((*ch >= 'a' && *ch <= 'z') || (*ch >= 'A' && *ch <= 'Z') ||
                (*ch >= '0' && *ch <= '9') || *ch == '-' || *ch == '.')
            {
                *output++ = *ch;
            }
            else
            {
                *output++ = '%';
                *output++ = hex[*ch >> 4];
                *output++ = hex[*ch & 15];
            }
        }
        *output = '\0';
        return output;
    }

    bool equals(JsonString value, const char* expected)
    {
        const auto length = std::strlen(expected);
        return value && value.size() == length &&
               std::memcmp(value.c_str(), expected, length) == 0;
    }
}

FetchStatus LocationResolver::select(JsonVariantConst response, const LocationConfig& query,
                                     LocationConfig& location)
{
    if (!response.is<JsonObjectConst>() || response["error"].as<bool>())
        return FetchStatus::InvalidResponse;
    if (response["results"].isUnbound())
        return response["generationtime_ms"].is<double>()
            ? FetchStatus::NoMatch : FetchStatus::InvalidResponse;

    const auto results = response["results"].as<JsonArrayConst>();
    if (results.isNull() || results.size() > MaxResults)
        return FetchStatus::InvalidResponse;

    bool invalid = false;
    LocationConfig selected = query;
    for (JsonObjectConst candidate : results)
    {
        const auto country = candidate["country_code"].as<JsonString>();
        if (!country || country.size() != 2)
        {
            invalid = true;
            continue;
        }
        if (!equals(country, query.countryCode))
            continue;

        const auto name = candidate["name"].as<JsonString>();
        const auto latitude = candidate["latitude"];
        const auto longitude = candidate["longitude"];
        if (!name || name.size() == 0 || name.size() >= sizeof(selected.name) ||
            std::strlen(name.c_str()) != name.size() || !validLocationName(name.c_str()) ||
            !latitude.is<double>() || latitude.is<bool>() ||
            !longitude.is<double>() || longitude.is<bool>() ||
            !validCoordinates(latitude.as<double>(), longitude.as<double>()))
        {
            invalid = true;
            continue;
        }
        selected.latitude = latitude.as<double>();
        selected.longitude = longitude.as<double>();
        std::strcpy(selected.name, name.c_str());
        selected.resolved = true;
        Serial.printf("[LOCATION] Selected result: %s\r\n", selected.name);
        location = selected;
        return FetchStatus::Success;
    }
    return invalid ? FetchStatus::InvalidResponse : FetchStatus::NoMatch;
}

FetchResult LocationResolver::resolve(const LocationConfig& query, uint32_t timeoutMs,
                                      LocationConfig& location)
{
    constexpr char prefix[] = "https://geocoding-api.open-meteo.com/v1/search?name=";
    constexpr char suffix[] = "&countryCode=%s&count=10&language=en&format=json";
    char url[sizeof(prefix) + ConfigurationLimits::MaxLocationSearchTermLength * 3 +
             sizeof(suffix) + sizeof(query.countryCode)];
    std::memcpy(url, prefix, sizeof(prefix) - 1);
    char* end = encode(query.searchTerm, url + sizeof(prefix) - 1);
    std::snprintf(end, sizeof(url) - (end - url), suffix, query.countryCode);

    JsonDocument response;
    const auto result = fetchOpenMeteoJson(url, timeoutMs, MaxGeocodingBodyBytes, response);
    if (result.status != FetchStatus::Success)
        return result;
    return {select(response.as<JsonVariantConst>(), query, location)};
}
