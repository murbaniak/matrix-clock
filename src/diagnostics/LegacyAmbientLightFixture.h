#pragma once

#include <ArduinoJson.h>
#include <cstring>

inline void useLegacyWeatherViews(JsonDocument& doc)
{
    auto display = doc["display"];
    display.remove("pressureUnit");
    display["views"].remove("humidity");
    display["views"].remove("pressure");
    auto rows = display["sequence"].as<JsonArray>();
    for (size_t i = rows.size(); i > 0; --i)
        if (rows[i - 1]["id"] == "humidity" || rows[i - 1]["id"] == "pressure")
            rows.remove(i - 1);
}

inline void useLegacyAppearanceLayers(JsonDocument& doc)
{
    useLegacyWeatherViews(doc);
    auto display = doc["display"];
    display.remove("appearance");
    for (auto view : display["views"].as<JsonObject>())
    {
        view.value().as<JsonObject>().remove("foregroundMode");
        view.value().as<JsonObject>().remove("temperatureGradient");
        auto appearance = view.value()["appearance"];
        if (appearance["foreground"].isUnbound())
            continue;
        auto foreground = appearance["foreground"];
        auto background = appearance["background"]["solid"];
        appearance["foregroundColor"] = foreground["color"].as<JsonVariantConst>();
        appearance["foregroundBrightness"] = foreground["brightness"].as<JsonVariantConst>();
        appearance["backgroundColor"] = background["color"].as<JsonVariantConst>();
        appearance["backgroundBrightness"] = background["brightness"].as<JsonVariantConst>();
        appearance.remove("foreground");
        appearance.remove("background");
    }
}

inline void useLegacyTextView(JsonDocument& doc)
{
    useLegacyAppearanceLayers(doc);
    auto display = doc["display"];
    auto views = display["views"];
    views["scrolling"].set(views["text"].as<JsonVariantConst>());
    views.remove("text");
    for (auto entry : display["sequence"].as<JsonArray>())
        if (const char* id = entry["id"]; id && std::strcmp(id, "text") == 0)
            entry["id"] = "scrolling";
}

inline void useLegacyWiFi(JsonDocument& doc)
{
    auto wifi = doc["services"]["wifi"];
    wifi["ssid"] = "Legacy fixture";
    wifi["channel"] = 0;
}

inline void useLegacyTemperatureUnits(JsonDocument& doc)
{
    auto display = doc["display"];
    const char* unit = display["temperatureUnit"];
    display["views"]["indoor"]["unit"] = unit;
    display["views"]["outdoor"]["unit"] = unit;
    display.remove("temperatureUnit");
}

inline void useLegacyRegionalFields(JsonDocument& doc)
{
    auto location = doc["device"]["location"];
    location["postalCode"] = location["searchTerm"].as<JsonVariantConst>();
    location.remove("searchTerm");
    auto display = doc["display"];
    display["views"]["time"]["use24HourFormat"] = display["use24HourFormat"].as<bool>();
    display["views"]["date"]["format"] = display["dateFormat"].as<JsonVariantConst>();
    display.remove("use24HourFormat");
    display.remove("dateFormat");
}

inline void useLegacyBrightness(JsonDocument& doc)
{
    auto brightness = doc["display"]["brightness"].as<JsonObject>();
    if (!brightness["minimumLevel"].isUnbound())
        return;
    brightness.remove("minBrightnessPercent");
    brightness.remove("maxBrightnessPercent");
    brightness.remove("fallbackBrightnessPercent");
    brightness.remove("filter");
    brightness.remove("hysteresis");
    brightness["minimumLevel"] = 2;
    brightness["maximumLevel"] = 255;
    brightness["fallbackLevel"] = 64;
    brightness["deadband"] = 2;
    for (auto entry : brightness["curve"].as<JsonArray>())
    {
        entry["level"] = entry["brightnessPercent"];
        entry.as<JsonObject>().remove("brightnessPercent");
    }
}

inline void useLegacyPresence(JsonDocument& doc, bool enabled = true)
{
    doc["sensors"].as<JsonObject>().remove("presence");
    auto service = doc["services"]["presence"].to<JsonObject>();
    service["enabled"] = enabled;
    service["pollIntervalMs"] = 100;
    service["sensorAbsenceTimeoutSeconds"] = 5;
    service["unavailableTimeoutMs"] = 3000;
    auto display = doc["display"]["presence"].to<JsonObject>();
    display["enabled"] = true;
    auto dimming = display["dimming"].to<JsonObject>();
    dimming["enabled"] = true;
    dimming["timeoutMs"] = 60000;
    dimming["brightnessPercent"] = 25;
    auto off = display["switchOff"].to<JsonObject>();
    off["enabled"] = true;
    off["timeoutMs"] = 300000;
}

inline void useLegacyAppearance(JsonDocument& doc)
{
    auto display = doc["display"].as<JsonObject>();
    auto overlays = display["overlays"].as<JsonObject>();
    if (overlays.isNull())
        return;

    const auto flatten = [](JsonObject component)
    {
        for (JsonPair property : component["appearance"].as<JsonObject>())
            component[property.key()] = property.value();
        component.remove("appearance");
    };
    for (JsonPair view : display["views"].as<JsonObject>())
        flatten(view.value().as<JsonObject>());
    display["brightnessOverlay"] = overlays["brightness"];
    flatten(display["brightnessOverlay"].as<JsonObject>());
    display["settingsMenu"] = overlays["settings"];
    display.remove("overlays");
}

inline void useLegacyAmbientLight(JsonDocument& doc, bool enabled = true, uint32_t pollMs = 500)
{
    useLegacyAppearance(doc);
    if (doc["services"]["presence"].isUnbound())
        useLegacyPresence(doc);
    useLegacyBrightness(doc);
    doc.remove("sensors");
    auto ambient = doc["services"]["ambientLight"].to<JsonObject>();
    ambient["enabled"] = enabled;
    ambient["pollIntervalMs"] = pollMs;
    ambient["smoothingTimeMs"] = 3000;
    ambient["unavailableTimeoutMs"] = 10000;
}
