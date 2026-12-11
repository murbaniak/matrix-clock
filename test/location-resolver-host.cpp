#include <Arduino.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include "src/services/LocationResolver.cpp"

namespace
{
    std::string queryUrl;
    const char* fixture;
}

void captureSerial(const char*) {}

bool validCoordinates(double latitude, double longitude)
{
    return latitude >= -90 && latitude <= 90 && longitude >= -180 && longitude <= 180;
}

bool validLocationName(const char* name)
{
    return *name != '\0';
}

FetchResult fetchOpenMeteoJson(const char* url, uint32_t timeout, JsonDocument& document)
{
    assert(timeout == 7500);
    queryUrl = url;
    assert(!deserializeJson(document, fixture));
    return {FetchStatus::Success};
}

int main()
{
    LocationConfig query;
    LocationConfig result;
    fixture = R"({"results":[
        {"country_code":"DE","name":"Wrong country","latitude":1,"longitude":2},
        {"country_code":"CH","name":"Invalid coordinates","latitude":95,"longitude":2},
        {"country_code":"CH","name":"First valid","latitude":47.31,"longitude":8.52},
        {"country_code":"CH","name":"Second valid","latitude":45,"longitude":7}
    ]})";
    const char* cases[][2] = {
        {"00123", "00123"},
        {"SW1A 1AA", "SW1A%201AA"},
        {"New Town", "New%20Town"},
        {"Z\xc3\xbcrich Stadt", "Z%C3%BCrich%20Stadt"},
        {"A&B + East", "A%26B%20%2B%20East"}
    };
    for (const auto& item : cases)
    {
        std::strcpy(query.searchTerm, item[0]);
        assert(LocationResolver::resolve(query, 7500, result).status == FetchStatus::Success);
        assert(queryUrl == std::string("https://geocoding-api.open-meteo.com/v1/search?name=") +
            item[1] + "&countryCode=CH&count=10&language=en&format=json");
        assert(result.resolved && std::strcmp(result.name, "First valid") == 0);
        assert(std::strcmp(result.searchTerm, item[0]) == 0);
    }
    fixture = R"({"results":[{"country_code":"PL","name":"Gdynia","latitude":54.5,"longitude":18.53}]})";
    assert(LocationResolver::resolve(query, 7500, result).status == FetchStatus::NoMatch);
    fixture = R"({"generationtime_ms":0.001})";
    assert(LocationResolver::resolve(query, 7500, result).status == FetchStatus::NoMatch);
    std::puts("PASS geocoding URL encoding, country filtering, provider order and no match");
}
