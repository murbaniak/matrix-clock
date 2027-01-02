#pragma once

#include <ArduinoJson.h>
#include "../config/ConfigurationExchange.h"
#include "../display/MeasurementFreshness.h"

class TelemetryService;

namespace RestReadModel
{
    enum class Route : uint8_t { Unknown, System, Config, Display, Sensors, Diagnostics };
    constexpr const char* paths[] = {
        "/api/v1/system", "/api/v1/config", "/api/v1/display", "/api/v1/sensors", "/api/v1/diagnostics"
    };

    struct Runtime : DisplayNavigation
    {
        bool ready = false;
        MeasurementFreshness::Policy policy;
        const TelemetryService* telemetry = nullptr;
    };

    Route route(const char* uri);
    void etag(const ConfigurationRevision& revision, char (&output)[46]);
    void system(JsonObject root, const char* name, const char* firmware, uint64_t uptime, uint32_t address);
    void display(JsonObject root, const DisplayNavigation& runtime);
    void sensors(JsonObject root, Runtime& runtime, uint64_t now, bool weatherEnabled);
    void diagnostics(JsonObject root, size_t freeHeap, size_t minHeap, size_t largest,
                     size_t total, size_t used, uint32_t displayStack, uint32_t weatherStack,
                     uint32_t httpStack);
}
