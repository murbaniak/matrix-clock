#include "WeatherTest.h"

#if DIAGNOSTICS_LEVEL >= 1

#include "LegacyAmbientLightFixture.h"

#include "../config/ConfigurationSerializer.h"
#include "../config/ConfigurationValidator.h"
#include "../services/LocationResolver.h"
#include "../services/OpenMeteoProvider.h"
#include "../app/AppEvents.h"
#include "../graphics/Font5x7.h"
#include "../graphics/FontSymbols.h"
#include "../views/IndoorTemperatureView.h"
#include "../views/OutdoorTemperatureView.h"

#include <StreamString.h>
#include <algorithm>
#include <initializer_list>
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
            {R"({"countryCode":"CH","searchTerm":"001 A-2.3","name":"","latitude":null,"longitude":null})", true, false},
            {R"({"countryCode":"","searchTerm":"","name":"","latitude":0,"longitude":0})", true, true},
            {R"({"countryCode":"CH","searchTerm":"8001","name":"Z\u00fcrich","latitude":-90,"longitude":180})", true, true},
            {R"({"countryCode":"CH","searchTerm":"8001","name":"","latitude":null,"longitude":8})", false, false},
            {R"({"countryCode":"CH","searchTerm":"8001","name":"","latitude":47,"longitude":null})", false, false},
            {R"({"countryCode":"CH","searchTerm":"8001","name":"","longitude":null})", false, false},
            {R"({"countryCode":"CH","searchTerm":"8001","name":"","latitude":null})", false, false},
            {R"({"countryCode":"CH","searchTerm":"8001","name":"","latitude":"","longitude":""})", false, false},
            {R"({"countryCode":"CH","searchTerm":"8001","name":"","latitude":true,"longitude":0})", false, false},
            {R"({"countryCode":"CH","searchTerm":"8001","name":"","latitude":[],"longitude":{}})", false, false},
            {R"({"countryCode":"CH","searchTerm":"8001","name":"","latitude":91,"longitude":0})", false, false},
            {R"({"countryCode":"CH","searchTerm":"8001","name":"","latitude":1e999,"longitude":0})", false, false},
            {R"({"countryCode":"","searchTerm":"8001","name":"","latitude":null,"longitude":null})", false, false},
            {R"({"countryCode":"CH","searchTerm":"","name":"","latitude":null,"longitude":null})", false, false},
            {R"({"countryCode":"ZZ","searchTerm":"8001","name":"","latitude":null,"longitude":null})", false, false},
            {R"({"countryCode":"CH","searchTerm":"8001","name":"","latitude":null,"longitude":null,"resolved":false})", false, false}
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
        useLegacyTextView(original);
        useLegacyWiFi(original);
        useLegacyTemperatureUnits(original);
        useLegacyRegionalFields(original);
        useLegacyAmbientLight(original);
        for (auto entry : original["display"]["sequence"].as<JsonArray>())
            entry["enabled"] = true;
        auto display = original["display"].as<JsonObject>();
        display.remove("manualViewTimeoutMs");
        display.remove("settingsMenu");
        display.remove("brightnessOverlay");
        display["brightness"].remove("manualPercent");
        display["brightness"].remove("automaticCorrectionPercent");
        display["brightness"]["manualLevel"] = 255;
        display["views"]["scrolling"]["pixelsPerSecond"] = 15;
        for (JsonPair pair : display["views"].as<JsonObject>())
        {
            auto view = pair.value().as<JsonObject>();
            view["color"] = view["foregroundColor"];
            for (const char* key : {"mode", "durationPolicy", "minimumDurationMs", "maximumDurationMs", "foregroundColor", "foregroundBrightness", "backgroundColor",
                                    "backgroundBrightness", "alignment", "overflow", "scrollMode", "scrollSpeed",
                                    "scrollStartDelayMs", "scrollEndDelayMs", "scrollGapPixels"})
                view.remove(key);
        }
        original["device"].remove("location");
        original["services"].remove("weather");
        original["device"]["name"] = "Legacy Clock";
        String legacy;
        serializeJson(original, legacy);
        bool migrated = false;
        check(ConfigurationSerializer::deserialize(reinterpret_cast<const uint8_t*>(legacy.c_str()),
                  legacy.length(), config, validation, &migrated) && migrated &&
              config.schemaVersion == ConfigurationLimits::SchemaVersion && !config.device.location.resolved &&
              strcmp(config.device.location.searchTerm, "8001") == 0 &&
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
        results[1]["name"] = "Second choice";
        check(LocationResolver::select(doc.as<JsonVariantConst>(), query, result) ==
              FetchStatus::Success && std::strcmp(result.name, "Zurich") == 0, "Take first valid result", passed);
        results.remove(1);
        results[0]["country_code"] = "DE";
        check(LocationResolver::select(doc.as<JsonVariantConst>(), query, result) ==
              FetchStatus::NoMatch, "Reject country mismatch", passed);
        results[0]["country_code"] = "CH";
        results[0]["postcodes"][0] = "8002";
        check(LocationResolver::select(doc.as<JsonVariantConst>(), query, result) ==
              FetchStatus::Success, "Accept provider match without exact postcode tag", passed);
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
        check(OpenMeteoProvider::parseCurrent(doc.as<JsonVariantConst>(), 1800000000, weather) &&
              !std::isfinite(weather.temperatureCelsius) && weather.humidityPercent == 70,
              "Keep humidity without temperature", passed);
        doc["current"].remove("relative_humidity_2m");
        check(!OpenMeteoProvider::parseCurrent(doc.as<JsonVariantConst>(), 1800000000, weather),
              "Reject missing weather data", passed);
    }

    void checkTemperatureLayout(bool& passed)
    {
        const Font5x7 font;
        const auto degree = font.getGlyph(0x00B0);
        check(degree.width == 3 && degree.rows[0] == 0b010 &&
              degree.rows[1] == 0b101 && degree.rows[2] == 0b010 &&
              degree.rows[3] == 0 && degree.rows[4] == 0 &&
              degree.rows[5] == 0 && degree.rows[6] == 0 &&
              font.spacing() == 1, "Degree glyph and spacing", passed);

        struct Case
        {
            const char* text;
            float celsius;
            int16_t textX;
            WeatherStatus status = WeatherStatus::Valid;
            bool fahrenheit = false;
        };
        constexpr Case cases[] = {
            {"0\xC2\xB0", 0, 17},
            {"9\xC2\xB0", 9, 17},
            {"23\xC2\xB0", 23, 11},
            {"99\xC2\xB0", 99, 11},
            {"-5\xC2\xB0", -5, 13},
            {"-15\xC2\xB0", -15, 7},
            {"-99\xC2\xB0", -99, 7},
            {"--\xC2\xB0", 0, 15, WeatherStatus::Unavailable},
            {"--\xC2\xB0", 0, 15, WeatherStatus::Stale},
            {"104\xC2\xB0", 40, 3, WeatherStatus::Valid, true},
        };

        FrameBuffer actualFrame;
        FrameBuffer expectedFrame;
        Graphics actual(actualFrame);
        Graphics expected(expectedFrame);
        actual.setFont(font);
        expected.setFont(font);

        for (const bool indoor : {true, false})
        {
            for (const auto& item : cases)
            {
                IndoorTemperatureView indoorView;
                OutdoorTemperatureView outdoorView;
                TemperatureView& view = indoor
                    ? static_cast<TemperatureView&>(indoorView) : outdoorView;

                TemperatureViewConfig config{};
                config.appearance.foregroundColor = MatrixColors::Green;
                config.showIcon = true;
                view.configure(config, item.fahrenheit ? TemperatureUnit::Fahrenheit : TemperatureUnit::Celsius);

                if (indoor)
                {
                    const bool valid = item.status == WeatherStatus::Valid;
                    indoorView.onEvent(AppEvents::createIndoorTemperatureChanged({0, item.celsius, valid, valid}));
                }
                else
                {
                    WeatherData observation;
                    observation.temperatureCelsius = item.celsius;
                    observation.status = WeatherStatus::Valid;
                    outdoorView.onEvent(AppEvents::createWeatherChanged(observation));
                    if (item.status != WeatherStatus::Valid)
                    {
                        observation.status = item.status;
                        outdoorView.onEvent(AppEvents::createWeatherChanged(observation));
                    }
                }
                actual.clear();
                expected.clear();
                view.render(actual, 0);
                if (!item.fahrenheit)
                {
                    const auto icon = indoor ? FontSymbols::House : FontSymbols::Tree;
                    expected.drawChar(1, 1, icon, config.appearance.foregroundColor);
                }
                expected.drawText(item.textX, 1, item.text, config.appearance.foregroundColor);
                check(std::equal(actualFrame.data(), actualFrame.data() + FrameBuffer::PixelCount,
                                 expectedFrame.data()), item.text, passed);
            }
        }

        IndoorTemperatureView view;
        TemperatureViewConfig config{};
        config.showIcon = false;
        view.configure(config);
        view.onEvent(AppEvents::createIndoorTemperatureChanged({0, 23.0f, true, true}));
        actual.clear();
        expected.clear();
        view.render(actual, 0);
        expected.drawText(6, 1, "23\xC2\xB0", config.appearance.foregroundColor);
        check(std::equal(actualFrame.data(), actualFrame.data() + FrameBuffer::PixelCount,
                         expectedFrame.data()), "Icon-disabled temperature is centered", passed);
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
    checkTemperatureLayout(passed);
    return passed ? Diagnostics::Result::Passed : Diagnostics::Result::Failed;
}

#endif
