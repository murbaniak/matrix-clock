#pragma once

#include <ArduinoJson.h>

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

inline void useLegacyAmbientLight(JsonDocument& doc, bool enabled = true, uint32_t pollMs = 500)
{
    useLegacyBrightness(doc);
    doc.remove("sensors");
    auto ambient = doc["services"]["ambientLight"].to<JsonObject>();
    ambient["enabled"] = enabled;
    ambient["pollIntervalMs"] = pollMs;
    ambient["smoothingTimeMs"] = 3000;
    ambient["unavailableTimeoutMs"] = 10000;
}
