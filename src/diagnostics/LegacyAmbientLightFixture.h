#pragma once

#include <ArduinoJson.h>

inline void useLegacyAmbientLight(JsonDocument& doc, bool enabled = true, uint32_t pollMs = 500)
{
    doc.remove("sensors");
    auto ambient = doc["services"]["ambientLight"].to<JsonObject>();
    ambient["enabled"] = enabled;
    ambient["pollIntervalMs"] = pollMs;
    ambient["smoothingTimeMs"] = 3000;
    ambient["unavailableTimeoutMs"] = 10000;
}
