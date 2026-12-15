#pragma once

#include "../app/AppEvents.h"
#include "../config/BackgroundMenuSettings.h"
#include "../config/ConfigurationDefaults.h"
#include "../config/ConfigurationSerializer.h"
#include "../config/ConfigurationValidator.h"
#include "../services/RestReadModel.h"
#include <memory>
#include <new>

namespace RestReadModelTest
{
    inline bool effectConfiguration(const ViewRegistry& registry, JsonArrayConst effects)
    {
        if (effects.size() != EffectRegistry::Count)
            return false;
        std::unique_ptr<ApplicationConfig> config(new (std::nothrow) ApplicationConfig);
        if (!config)
            return false;
        ValidationResult validation;
        JsonDocument json;
        for (uint8_t i = 0; i < EffectRegistry::Count; ++i)
        {
            ConfigurationDefaults::apply(*config, ConfigurationProfile::Wokwi);
            const auto& effect = EffectRegistry::Effects[i];
            BackgroundMenuSettings::Values menu;
            if (effects[i]["id"] != effect.id || effects[i]["name"] != effect.name ||
                !menu.set(BackgroundMenuSettings::Effect, ChoiceValue{i}))
                return false;
            config->display.appearance.animation.effect = menu.animation.effect;
            config->display.views.text.appearance.animation.effect = menu.animation.effect;
            if (!ConfigurationValidator::validate(*config, registry, validation) ||
                !ConfigurationSerializer::buildDocument(*config, json))
                return false;
            config->display.appearance.animation.effect = BackgroundEffect::Checkerboard;
            config->display.views.text.appearance.animation.effect = BackgroundEffect::Checkerboard;
            if (!ConfigurationSerializer::decodeDocument(json.as<JsonVariantConst>(), *config, validation) ||
                config->schemaVersion != ConfigurationLimits::SchemaVersion ||
                config->display.appearance.animation.effect != menu.animation.effect ||
                config->display.views.text.appearance.animation.effect != menu.animation.effect)
                return false;
        }
        json["display"]["appearance"]["background"]["animation"]["effect"] = "unknown";
        return !ConfigurationSerializer::decodeDocument(json.as<JsonVariantConst>(), *config, validation);
    }

    inline bool run(const ViewRegistry& registry)
    {
        using namespace RestReadModel;
        if (route("/api/v1/config?check=1") != Route::Config ||
            route("/api/v1/system/restart") != Route::Unknown ||
            route("/api/v1/sensors-extra") != Route::Unknown ||
            route("/api/v1/diagnostics") != Route::Diagnostics)
            return false;

        char tag[46];
        ConfigurationRevision revision{{0xab}, UINT32_MAX};
        etag(revision, tag);
        if (std::strcmp(tag, "\"ab000000000000000000000000000000-4294967295\""))
            return false;

        JsonDocument body;
        system(body.to<JsonObject>(), "Matrix Clock", "test", 12, 0xC0A801FE);
        if (body.size() != 6 || body["wifi"]["ipv4"] != "192.168.1.254" ||
            body["wifi"]["connected"] != true || body["profile"] != "wokwi" ||
            body["uptimeMs"] != 12 ||
            !effectConfiguration(registry, body["backgroundEffects"].as<JsonArrayConst>()))
            return false;
        system(body.to<JsonObject>(), "Matrix Clock", "test", 20, 0);
        if (body["wifi"]["connected"] != false || !body["wifi"]["ipv4"].isNull())
            return false;

        Runtime runtime;
        runtime.viewId = "outdoor";
        runtime.mode = 1;
        runtime.presence = 1;
        runtime.automatic = true;
        runtime.outputBrightness = 10;
        display(body.to<JsonObject>(), runtime);
        if (body.size() != 6 || body["viewId"] != "outdoor" || body["mode"] != "manual" ||
            body["presence"] != "dimmed" || body["brightnessMode"] != "automatic" ||
            body["outputBrightness"] != 10 || body["brightnessOverlay"] != false)
            return false;

        runtime.indoor = AppEvents::createIndoorTemperatureChanged({100, 0, true, true});
        runtime.ambient = AppEvents::createAmbientLightChanged({100, 0, true, true});
        runtime.radar = AppEvents::createPresenceChanged({100, false, false, false, true});
        WeatherData observation;
        observation.status = WeatherStatus::Valid;
        observation.receivedMs = 100;
        observation.freshnessMs = 10;
        observation.temperatureCelsius = 23;
        runtime.weather = AppEvents::createWeatherChanged(observation);
        sensors(body.to<JsonObject>(), runtime, 109, true);
        if (body.size() != 4 || body["indoorTemperature"]["status"] != "valid" ||
            body["indoorTemperature"]["celsius"].isNull() || body["indoorTemperature"]["celsius"] != 0 ||
            body["ambientLight"]["lux"].isNull() || body["ambientLight"]["lux"] != 0 ||
            body["presence"]["status"] != "invalid" || !body["presence"]["moving"].isNull() ||
            body["weather"]["status"] != "valid" || body["weather"]["ageMs"] != 9)
            return false;
        runtime.policy.indoor.timeoutMs = 10;
        runtime.policy.ambient.enabled = false;
        runtime.radar = {};
        sensors(body.to<JsonObject>(), runtime, 110, true);
        if (body["indoorTemperature"]["status"] != "stale" || !body["indoorTemperature"]["celsius"].isNull() ||
            body["ambientLight"]["status"] != "disabled" || body["presence"]["status"] != "unavailable" ||
            !body["presence"]["ageMs"].isNull() ||
            body["weather"]["status"] != "stale" || !body["weather"]["celsius"].isNull())
            return false;

        diagnostics(body.to<JsonObject>(), 16384, 8192, 4096, 0, 0, 2048, 0, 3000);
        return body.size() == 5 && body["freeHeapBytes"] == 16384 &&
               body["minimumFreeHeapBytes"] == 8192 && body["largestFreeBlockBytes"] == 4096 &&
               body["littleFs"]["usedBytes"].isNull() &&
               body["taskStackHeadroomBytes"]["display"] == 2048 &&
               body["taskStackHeadroomBytes"]["weather"].isNull() &&
               body["taskStackHeadroomBytes"]["http"] == 3000;
    }
}
