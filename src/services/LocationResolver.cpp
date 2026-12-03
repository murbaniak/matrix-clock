#include "LocationResolver.h"
#include "HttpsJson.h"

#include <cstdio>
#include <cstring>

namespace
{
    constexpr size_t MaxResults = 10;

    void encode(const char* input, char* output)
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

    unsigned matches = 0;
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

        // A positive postcode association is required. A name match alone
        // cannot distinguish incomplete postcode coverage from a fuzzy hit.
        bool postcodeMatches = false;
        for (JsonString postcode : candidate["postcodes"].as<JsonArrayConst>())
            postcodeMatches |= equals(postcode, query.postalCode);
        if (!postcodeMatches)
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
        ++matches;
        Serial.printf("[LOCATION] Suitable result %u: %s\r\n", matches, selected.name);
    }
    if (matches > 1 || (matches == 1 && results.size() == MaxResults))
        return FetchStatus::Ambiguous;
    if (invalid)
        return FetchStatus::InvalidResponse;
    if (matches == 0)
        return FetchStatus::NoMatch;
    location = selected;
    return FetchStatus::Success;
}

FetchResult LocationResolver::resolve(const LocationConfig& query, uint32_t timeoutMs,
                                      LocationConfig& location)
{
    char country[sizeof(query.countryCode) * 3];
    char postcode[sizeof(query.postalCode) * 3];
    encode(query.countryCode, country);
    encode(query.postalCode, postcode);
    char url[192];
    std::snprintf(url, sizeof(url),
        "https://geocoding-api.open-meteo.com/v1/search?name=%s&countryCode=%s&count=%u&language=en&format=json",
        postcode, country, static_cast<unsigned>(MaxResults));

    JsonDocument response;
    const auto result = fetchOpenMeteoJson(url, timeoutMs, response);
    if (result.status != FetchStatus::Success)
        return result;
    return {select(response.as<JsonVariantConst>(), query, location)};
}
