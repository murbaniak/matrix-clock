#pragma once

#include <ArduinoJson.h>
#include "../config/ConfigurationExchange.h"
#include "../display/MeasurementFreshness.h"

namespace RestReadModel
{
    enum class Route : uint8_t { Unknown, System, Config, Display, Sensors, Diagnostics };
    constexpr const char* paths[] = {
        "/api/v1/system", "/api/v1/config", "/api/v1/display", "/api/v1/sensors", "/api/v1/diagnostics"
    };

    struct Runtime
    {
        const char* viewId = nullptr; // NormalViewIds storage has static lifetime.
        uint8_t mode = 0;
        uint8_t outputBrightness = 0;
        uint8_t presence = 0;
        bool automatic = false;
        bool overlay = false;
        bool ready = false;
        MeasurementFreshness::Policy policy;
        Event indoor, ambient, radar, weather;
    };

    Route route(const char* uri);
    void etag(const ConfigurationRevision& revision, char (&output)[46]);
    void system(JsonObject root, const char* name, const char* firmware, uint64_t uptime, uint32_t address);
    void display(JsonObject root, const Runtime& runtime);
    void sensors(JsonObject root, Runtime& runtime, uint64_t now, bool weatherEnabled);
    void diagnostics(JsonObject root, size_t freeHeap, size_t minHeap, size_t largest,
                     size_t total, size_t used, uint32_t displayStack, uint32_t weatherStack,
                     uint32_t httpStack);
}
