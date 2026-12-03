#include "WeatherTest.h"

#if DIAGNOSTICS_LEVEL >= 1

#include "../config/ConfigurationSerializer.h"
#include "../config/ConfigurationValidator.h"
#include "../services/LocationResolver.h"
#include "../services/OpenMeteoProvider.h"
#include "../app/AppEvents.h"

#include <StreamString.h>
#include <cmath>
#include <memory>
#include <new>

namespace
{
    void check(bool condition, const char* label, bool& passed)
    {
        if (!condition)
        {
            passed = false;
            Serial.printf("[WEATHER TEST] FAIL: %s\r\n", label);
        }
    }

    void checkCoordinates(ApplicationConfig& config, ValidationResult& validation, bool& passed)
    {
        config.device.location.latitude = 12;
        config.device.location.longitude = 34;
        StreamString baseline;
        JsonDocument original;
        if (!ConfigurationSerializer::serialize(config, baseline, false) ||
            deserializeJson(original, baseline.c_str()))
        {
            check(false, "Generate schema 2 fixture", passed);
            return;
        }

        const auto coordinates = original["device"]["location"];
        check(coordinates["latitude"].isNull() && coordinates["longitude"].isNull() &&
              !coordinates["latitude"].isUnbound() && coordinates["resolved"].isUnbound(),
              "Unresolved values serialize as explicit null", passed);

        struct Case
        {
            const char* location;
            bool valid;
            bool resolved;
        };
        constexpr Case cases[] = {
            {R"({"countryCode":"CH","postalCode":"001 A-2.3","name":"","latitude":null,"longitude":null})", true, false},
            {R"({"countryCode":"","postalCode":"","name":"","latitude":0,"longitude":0})", true, true},
            {R"({"countryCode":"CH","postalCode":"8001","name":"Z\u00fcrich","latitude":-90,"longitude":180})", true, true},
            {R"({"countryCode":"CH","postalCode":"8001","name":"","latitude":null,"longitude":8})", false, false},
            {R"({"countryCode":"CH","postalCode":"8001","name":"","latitude":47,"longitude":null})", false, false},
            {R"({"countryCode":"CH","postalCode":"8001","name":"","longitude":null})", false, false},
            {R"({"countryCode":"CH","postalCode":"8001","name":"","latitude":null})", false, false},
            {R"({"countryCode":"CH","postalCode":"8001","name":"","latitude":"","longitude":""})", false, false},
            {R"({"countryCode":"CH","postalCode":"8001","name":"","latitude":true,"longitude":0})", false, false},
            {R"({"countryCode":"CH","postalCode":"8001","name":"","latitude":[],"longitude":{}})", false, false},
            {R"({"countryCode":"CH","postalCode":"8001","name":"","latitude":91,"longitude":0})", false, false},
            {R"({"countryCode":"CH","postalCode":"8001","name":"","latitude":1e999,"longitude":0})", false, false},
            {R"({"countryCode":"","postalCode":"8001","name":"","latitude":null,"longitude":null})", false, false},
            {R"({"countryCode":"CH","postalCode":"","name":"","latitude":null,"longitude":null})", false, false},
            {R"({"countryCode":"ZZ","postalCode":"8001","name":"","latitude":null,"longitude":null})", false, false},
            {R"({"countryCode":"CH","postalCode":"8001","name":"","latitude":null,"longitude":null,"resolved":false})", false, false}
        };

        for (const auto& item : cases)
        {
            JsonDocument document = original;
            JsonDocument location;
            const auto parsed = deserializeJson(location, item.location);
            document["device"]["location"].set(location.as<JsonVariantConst>());
            String json;
            serializeJson(document, json);
            const bool valid = !parsed && ConfigurationSerializer::deserialize(
                reinterpret_cast<const uint8_t*>(json.c_str()), json.length(), config, validation) &&
                ConfigurationValidator::validate(config, validation);
            check(valid == item.valid && (!valid || config.device.location.resolved == item.resolved),
                  item.location, passed);
        }

        config = ApplicationConfig{};
        config.device.location.resolved = true;
        config.device.location.latitude = 47.12345678;
        config.device.location.longitude = 8.98765432;
        StreamString roundTrip;
        check(ConfigurationSerializer::serialize(config, roundTrip, false) &&
              ConfigurationSerializer::deserialize(roundTrip, config, validation) &&
              config.device.location.resolved &&
              std::abs(config.device.location.latitude - 47.12345678) < 1e-7 &&
              std::abs(config.device.location.longitude - 8.98765432) < 1e-7,
              "Resolved coordinates retain precision", passed);

        config.services.weather.staleTimeoutMs = config.services.weather.updateIntervalMs;
        check(!ConfigurationValidator::validate(config, validation), "Invalid stale timeout", passed);

        original["schemaVersion"] = 1;
        original["device"].remove("location");
        original["services"].remove("weather");
        original["device"]["name"] = "Legacy Clock";
        String legacy;
        serializeJson(original, legacy);
        bool migrated = false;
        check(ConfigurationSerializer::deserialize(reinterpret_cast<const uint8_t*>(legacy.c_str()),
                  legacy.length(), config, validation, &migrated) && migrated &&
              config.schemaVersion == 2 && !config.device.location.resolved &&
              strcmp(config.device.location.postalCode, "8001") == 0 &&
              strcmp(config.device.name, "Legacy Clock") == 0,
              "Strict v1 migration preserves existing settings and adds defaults", passed);
    }

    void checkResponses(bool& passed)
    {
        JsonDocument doc;
        LocationConfig query;
        LocationConfig result;
        deserializeJson(doc, R"({"results":[{"country_code":"CH","postcodes":["8001"],"name":"Zurich","latitude":47.36,"longitude":8.55}]})");
        check(LocationResolver::select(doc.as<JsonVariantConst>(), query, result) ==
              FetchStatus::Success && result.resolved, "Resolve exact postcode", passed);
        auto results = doc["results"].as<JsonArray>();
        results.add(results[0]);
        check(LocationResolver::select(doc.as<JsonVariantConst>(), query, result) ==
              FetchStatus::Ambiguous, "Reject ambiguous postcode", passed);
        results.remove(1);
        results[0]["country_code"] = "DE";
        check(LocationResolver::select(doc.as<JsonVariantConst>(), query, result) ==
              FetchStatus::NoMatch, "Reject country mismatch", passed);
        results[0]["country_code"] = "CH";
        results[0]["postcodes"][0] = "8002";
        check(LocationResolver::select(doc.as<JsonVariantConst>(), query, result) ==
              FetchStatus::NoMatch, "Reject postcode mismatch", passed);
        results[0]["postcodes"][0] = "8001";
        results[0]["latitude"] = true;
        check(LocationResolver::select(doc.as<JsonVariantConst>(), query, result) ==
              FetchStatus::InvalidResponse, "Reject invalid geocoding response", passed);

        deserializeJson(doc, R"({"utc_offset_seconds":0,"current_units":{"time":"unixtime","temperature_2m":"\u00b0C","apparent_temperature":"\u00b0C","relative_humidity_2m":"%","wind_speed_10m":"km/h","weather_code":"wmo code"},"current":{"time":1800000000,"temperature_2m":-3.5,"apparent_temperature":-4,"relative_humidity_2m":70,"wind_speed_10m":15,"is_day":0,"weather_code":71}})");
        WeatherData weather;
        check(OpenMeteoProvider::parseCurrent(doc.as<JsonVariantConst>(), 1800000000, weather) &&
              weather.temperatureCelsius == -3.5f && weather.condition == WeatherCondition::Snow,
              "Parse negative temperature and normalize condition", passed);
        doc["current"]["weather_code"] = 111;
        doc["current"]["temperature_2m"] = 20;
        check(OpenMeteoProvider::parseCurrent(doc.as<JsonVariantConst>(), 1800000000, weather) &&
              weather.temperatureCelsius == 20 && weather.condition == WeatherCondition::Unknown,
              "Accept positive temperature and an unknown condition code", passed);
        weather.status = WeatherStatus::Stale;
        const auto event = AppEvents::createWeatherChanged(weather);
        WeatherData restored;
        check(event.getPayload(restored) && restored.status == WeatherStatus::Stale &&
              event.policy().queue == QueuePolicy::ReplacePending &&
              event.policy().retention == RetentionPolicy::RetainLatest,
              "Weather event carries freshness with replace and retain policies", passed);
        check(!OpenMeteoProvider::parseCurrent(doc.as<JsonVariantConst>(), 1799998000, weather),
              "Reject implausible future observation", passed);
        doc["current"].remove("temperature_2m");
        check(!OpenMeteoProvider::parseCurrent(doc.as<JsonVariantConst>(), 1800000000, weather),
              "Reject missing weather data", passed);
    }
}

Diagnostics::Result runWeatherTests()
{
    std::unique_ptr<ApplicationConfig> config(new (std::nothrow) ApplicationConfig{});
    std::unique_ptr<ValidationResult> validation(new (std::nothrow) ValidationResult{});
    if (!config || !validation)
        return Diagnostics::Result::Incomplete;
    bool passed = true;
    checkCoordinates(*config, *validation, passed);
    checkResponses(passed);
    return passed ? Diagnostics::Result::Passed : Diagnostics::Result::Failed;
}

#endif
