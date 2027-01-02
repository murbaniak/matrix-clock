#include "RestDevelopment.h"
#if MATRIX_CLOCK_HTTP

#include "RestReadModel.h"
#include "TelemetryService.h"
#include "RestRuntimeCommand.h"
#include "RestRequestPath.h"
#include "LocalAddress.h"
#include "../display/effects/EffectRegistry.h"
#include <cmath>
#include <cstring>

namespace RestReadModel
{
    Route route(const char* uri)
    {
        for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i)
            if (RestRequestPath::matches(uri, paths[i]))
                return static_cast<Route>(i + 1);
        return Route::Unknown;
    }

    void etag(const ConfigurationRevision& revision, char (&output)[46])
    {
        constexpr char Hex[] = "0123456789abcdef";
        output[0] = '"';
        size_t i = 1;
        for (const auto byte : revision.boot)
        {
            output[i++] = Hex[byte >> 4];
            output[i++] = Hex[byte & 15];
        }
        std::snprintf(output + i, sizeof(output) - i, "-%lu\"", static_cast<unsigned long>(revision.revision));
    }

    void system(JsonObject root, const char* name, const char* firmware, uint64_t uptime, uint32_t address)
    {
        root["deviceName"] = name;
        root["firmware"] = firmware;
        root["profile"] = "wokwi";
        root["uptimeMs"] = uptime;
        auto effects = root["backgroundEffects"].to<JsonArray>();
        for (const auto& effect : EffectRegistry::Effects)
        {
            auto option = effects.add<JsonObject>();
            option["id"] = effect.id;
            option["name"] = effect.name;
        }
        auto wifi = root["wifi"].to<JsonObject>();
        wifi["connected"] = address != 0;
        char ip[16];
        if (address)
        {
            formatLocalAddress(address, ip, sizeof(ip));
            wifi["ipv4"] = ip;
        }
        else
            wifi["ipv4"] = nullptr;
    }

    void display(JsonObject root, const DisplayNavigation& runtime)
    {
        static constexpr const char* Modes[] = {"sequence", "manual", "modal"};
        static constexpr const char* Presence[] = {"active", "dimmed", "off"};
        root["viewId"] = runtime.viewId;
        root["mode"] = Modes[runtime.mode];
        root["brightnessMode"] = runtime.automatic ? "automatic" : "manual";
        root["outputBrightness"] = runtime.outputBrightness;
        root["presence"] = Presence[runtime.presence];
        root["brightnessOverlay"] = runtime.overlay;
        root["enabled"] = runtime.enabled;
        auto test = root["test"].to<JsonObject>();
        test["active"] = runtime.testActive;
        test["selection"] = RestRuntimeCommand::ledMatrixTestToken(runtime.testSelection);
        test["pattern"] = RestRuntimeCommand::ledMatrixTestToken(runtime.testPattern);
    }

    namespace
    {
        template<typename Sample>
        bool sensor(JsonObject object, const Sample& sample, bool received, uint64_t now,
                    const MeasurementFreshness::StreamPolicy& policy)
        {
            const bool valid = policy.enabled && received && sample.valid && sample.available;
            const bool timestamp = received && (sample.available || sample.monotonicMs != 0);
            object["status"] = !policy.enabled ? "disabled" : !received || !sample.available ? "unavailable" :
                valid ? "valid" : now - sample.monotonicMs >= policy.timeoutMs ? "stale" : "invalid";
            if (timestamp)
                object["ageMs"] = now - sample.monotonicMs;
            else
                object["ageMs"] = nullptr;
            return valid;
        }
    }

    void sensors(JsonObject root, Runtime& runtime, uint64_t now, bool weatherEnabled)
    {
        const auto indoor = MeasurementFreshness::evaluateIndoor(
            runtime.telemetry ? runtime.telemetry->indoorTemperature() : IndoorTemperatureData{},
            runtime.policy.indoor, now);
        const auto indoorNow = MeasurementFreshness::sampleReadTime(indoor.monotonicMs, now);
        auto temperature = root["indoorTemperature"].to<JsonObject>();
        if (sensor(temperature, indoor, runtime.telemetry != nullptr, indoorNow, runtime.policy.indoor) &&
            std::isfinite(indoor.celsius))
            temperature["celsius"] = indoor.celsius;
        else
            temperature["celsius"] = nullptr;
        if (runtime.policy.indoor.enabled && indoor.available && indoor.stale)
            temperature["status"] = "stale";

        const auto ambient = MeasurementFreshness::evaluateAmbient(
            runtime.telemetry ? runtime.telemetry->ambientLight() : AmbientLightData{}, runtime.policy.ambient, now);
        auto light = root["ambientLight"].to<JsonObject>();
        const auto ambientNow = MeasurementFreshness::ambientReadTime(ambient, now);
        if (sensor(light, ambient, runtime.telemetry != nullptr, ambientNow, runtime.policy.ambient) &&
            std::isfinite(ambient.lux))
            light["lux"] = ambient.lux;
        else
            light["lux"] = nullptr;
        if (runtime.policy.ambient.enabled && ambient.available && ambient.stale)
            light["status"] = "stale";

        const auto radar = MeasurementFreshness::evaluatePresence(
            runtime.telemetry ? runtime.telemetry->presence() : PresenceData{}, runtime.policy.presence, now);
        const auto presenceNow = MeasurementFreshness::sampleReadTime(radar.monotonicMs, now);
        auto presence = root["presence"].to<JsonObject>();
        if (sensor(presence, radar, runtime.telemetry != nullptr, presenceNow, runtime.policy.presence))
        {
            presence["moving"] = radar.moving;
            presence["stationary"] = radar.stationary;
        }
        else
        {
            presence["moving"] = nullptr;
            presence["stationary"] = nullptr;
        }

        const auto observation = weatherEnabled && runtime.telemetry ? runtime.telemetry->weather(now) : WeatherData{};
        auto weather = root["weather"].to<JsonObject>();
        weather["status"] = !weatherEnabled ? "disabled" : observation.status == WeatherStatus::Valid ? "valid" :
            observation.status == WeatherStatus::Stale ? "stale" : "unavailable";
        if (observation.status == WeatherStatus::Unavailable)
            weather["ageMs"] = nullptr;
        else
            weather["ageMs"] = MeasurementFreshness::sampleReadTime(observation.receivedMs, now) - observation.receivedMs;
        const bool valid = weatherEnabled && observation.status == WeatherStatus::Valid;
        weather["humidityPercent"] = nullptr;
        weather["pressureHpa"] = nullptr;
        weather["pressureTrend"] = "unknown";
        if (valid && std::isfinite(observation.humidityPercent))
            weather["humidityPercent"] = observation.humidityPercent;
        if (valid && std::isfinite(observation.pressureHpa))
        {
            weather["pressureHpa"] = observation.pressureHpa;
            weather["pressureTrend"] = observation.trend == PressureTrend::Rising ? "rising" :
                observation.trend == PressureTrend::Falling ? "falling" :
                observation.trend == PressureTrend::Stable ? "stable" : "unknown";
        }
        if (valid && std::isfinite(observation.temperatureCelsius))
            weather["celsius"] = observation.temperatureCelsius;
        else
            weather["celsius"] = nullptr;
    }

    void diagnostics(JsonObject root, size_t freeHeap, size_t minHeap, size_t largest, size_t total,
                     size_t used, uint32_t displayStack, uint32_t weatherStack, uint32_t httpStack)
    {
        root["freeHeapBytes"] = freeHeap;
        root["minimumFreeHeapBytes"] = minHeap;
        root["largestFreeBlockBytes"] = largest;
        auto fs = root["littleFs"].to<JsonObject>();
        if (total)
        {
            fs["totalBytes"] = total;
            fs["usedBytes"] = used;
        }
        else
        {
            fs["totalBytes"] = nullptr;
            fs["usedBytes"] = nullptr;
        }
        auto stacks = root["taskStackHeadroomBytes"].to<JsonObject>();
        if (displayStack)
            stacks["display"] = displayStack;
        else
            stacks["display"] = nullptr;
        if (weatherStack)
            stacks["weather"] = weatherStack;
        else
            stacks["weather"] = nullptr;
        stacks["http"] = httpStack;
    }
}
#endif
