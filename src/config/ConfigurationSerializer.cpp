#include "../display/effects/EffectRegistry.h"
#include "../diagnostics/StartupHeapTrace.h"
#include "DisplayPresenceConfig.h"
#include "AuxButtonConfig.h"
#include "../display/BrightnessAdjustment.h"
#include "ConfigurationValidator.h"
#include "BoardConfig.h"
#include <cstring>
#include <cmath>
#include <limits>
#include <type_traits>
#include <ArduinoJson.h>
#include <cstdio>

#include <memory>
#include <new>

#include "ConfigurationSerializer.h"
#include "ConfigurationHeapDiagnostics.h"
#include "ConfigurationColor.h"
#include "ValidationResult.h"

namespace
{
    // --------------------------------------------------
    // Common value serialization
    // --------------------------------------------------

    void serializeColor(
        JsonObject object,
        const char* key,
        const MatrixColor& color)
    {
        ConfigurationColor::Text buffer;
        ConfigurationColor::format(color, buffer);
        object[key] = buffer;
    }

    const char* serializeBrightnessMode(
        BrightnessMode mode)
    {
        switch (mode)
        {
            case BrightnessMode::Manual:
                return "manual";

            case BrightnessMode::Automatic:
                return "automatic";
        }

        return "invalid";
    }

    const char* serializeDateFormat(
        DateFormat format)
    {
        switch (format)
        {
            case DateFormat::DayMonth:
                return "dayMonth";

            case DateFormat::MonthDay:
                return "monthDay";
        }

        return "invalid";
    }

    const char* serializeTemperatureUnit(
        TemperatureUnit unit)
    {
        switch (unit)
        {
            case TemperatureUnit::Celsius:
                return "celsius";

            case TemperatureUnit::Fahrenheit:
                return "fahrenheit";
        }

        return "invalid";
    }

    // --------------------------------------------------
    // Device configuration
    // --------------------------------------------------

    void serializeDevice(
        JsonObject object,
        const DeviceConfig& config)
    {
        object["name"] = config.name;
        auto location = object["location"].to<JsonObject>();
        location["countryCode"] = config.location.countryCode;
        location["searchTerm"] = config.location.searchTerm;
        location["name"] = config.location.name;
        if (config.location.resolved)
        {
            location["latitude"] = config.location.latitude;
            location["longitude"] = config.location.longitude;
        }
        else
        {
            location["latitude"] = nullptr;
            location["longitude"] = nullptr;
        }
    }

    // --------------------------------------------------
    // Service configurations
    // --------------------------------------------------

    void serializeWiFi(
        JsonObject object,
        const WiFiConfig& config)
    {
        object["enabled"] = config.enabled;

        object["connectionTimeoutMs"] =
            config.connectionTimeoutMs;

        object["reconnectDelayMs"] =
            config.reconnectDelayMs;

        object["pollIntervalMs"] =
            config.pollIntervalMs;
    }

    void serializeDateTime(
        JsonObject object,
        const DateTimeConfig& config)
    {
        object["timezone"] = config.timezone;

        JsonArray servers =
            object["ntpServers"].to<JsonArray>();

        for (size_t i = 0;
             i < ConfigurationLimits::MaxNtpServers;
             ++i)
        {
            servers.add(config.ntpServers[i]);
        }

        object["syncIntervalMs"] =
            config.syncIntervalMs;
    }

    void serializeAmbientLight(
        JsonObject object,
        const AmbientLightConfig& config)
    {
        object["enabled"] = config.enabled;

        object["sampleIntervalMs"] = config.sampleIntervalMs;
        object["retryIntervalMs"] = config.retryIntervalMs;
        object["staleTimeoutMs"] = config.staleTimeoutMs;
        object["failureThreshold"] = config.failureThreshold;
    }

    void serializeTemperatureSensor(JsonObject object, const TemperatureSensorConfig& config)
    {
        object["enabled"] = config.enabled;
        object["sampleIntervalMs"] = config.sampleIntervalMs;
        object["retryIntervalMs"] = config.retryIntervalMs;
        object["staleTimeoutMs"] = config.staleTimeoutMs;
        object["failureThreshold"] = config.failureThreshold;
    }

    void serializePresence(
        JsonObject object,
        const PresenceConfig& config)
    {
        object["enabled"] = config.enabled;

        object["retryIntervalMs"] = config.retryIntervalMs;
        object["staleTimeoutMs"] = config.staleTimeoutMs;
        object["failureThreshold"] = config.failureThreshold;
        object["inactivityTimeoutMs"] = config.inactivityTimeoutMs;
        object["inactiveMode"] = config.inactiveMode == PresenceInactiveMode::Dimmed
            ? "dimmed" : config.inactiveMode == PresenceInactiveMode::Off ? "off" : "invalid";
        object["dimBrightnessPercent"] = config.dimBrightnessPercent;
    }

    void serializeServices(
        JsonObject object,
        const ServicesConfig& config)
    {
        serializeWiFi(
            object["wifi"].to<JsonObject>(),
            config.wifi
        );

        serializeDateTime(
            object["dateTime"].to<JsonObject>(),
            config.dateTime
        );

        auto weather = object["weather"].to<JsonObject>();
        weather["enabled"] = config.weather.enabled;
        weather["provider"] = config.weather.provider == WeatherProviderType::OpenMeteo
            ? "openMeteo" : "invalid";
        weather["updateIntervalMs"] = config.weather.updateIntervalMs;
        weather["retryIntervalMs"] = config.weather.retryIntervalMs;
        weather["requestTimeoutMs"] = config.weather.requestTimeoutMs;
        weather["staleTimeoutMs"] = config.weather.staleTimeoutMs;

    }

    // --------------------------------------------------
    // Brightness configuration
    // --------------------------------------------------

    void serializeBrightness(
        JsonObject object,
        const BrightnessConfig& config,
        uint16_t schemaVersion)
    {
        object["mode"] =
            serializeBrightnessMode(config.mode);

        object["manualPercent"] = config.manualPercent;
        object["automaticCorrectionPercent"] = config.automaticCorrectionPercent;
        if (schemaVersion >= 25)
            object["gammaTenths"] = config.gammaTenths;

        object["minBrightnessPercent"] = config.minBrightnessPercent;
        object["maxBrightnessPercent"] = config.maxBrightnessPercent;
        object["fallbackBrightnessPercent"] = config.fallbackBrightnessPercent;
        auto filter = object["filter"].to<JsonObject>();
        filter["riseTimeConstantMs"] = config.filter.riseTimeConstantMs;
        filter["fallTimeConstantMs"] = config.filter.fallTimeConstantMs;
        auto hysteresis = object["hysteresis"].to<JsonObject>();
        hysteresis["absoluteLevels"] = config.hysteresis.absoluteLevels;
        hysteresis["relativePercent"] = config.hysteresis.relativePercent;

        object["transitionMs"] =
            config.transitionMs;

        JsonArray curve =
            object["curve"].to<JsonArray>();

        for (size_t i = 0;
             i < config.curvePointCount;
             ++i)
        {
            const auto& point = config.curve[i];

            JsonObject entry =
                curve.add<JsonObject>();

            entry["lux"] = point.lux;
            entry["brightnessPercent"] = point.brightnessPercent;
        }
    }

    // --------------------------------------------------
    // Display presence configuration
    // --------------------------------------------------

    void serializeSequence(
        JsonArray array,
        const DisplaySequenceConfig& config)
    {
        for (size_t i = 0;
             i < config.entryCount;
             ++i)
        {
            const auto& entry = config.entries[i];

            JsonObject object =
                array.add<JsonObject>();

            object["id"] = entry.id;
            object["durationMs"] = entry.durationMs;
        }
    }

    // --------------------------------------------------
    // Individual view configurations
    // --------------------------------------------------

    constexpr const char* AlignmentNames[] = {"left", "center", "right"};
    constexpr const char* OverflowNames[] = {"clip", "scroll"};
    constexpr const char* ScrollModeNames[] = {"once", "loop", "bounce"};

    template<typename Enum, size_t N>
    const char* presentationName(Enum value, const char* const (&names)[N])
    {
        const auto index = static_cast<size_t>(value);
        return index < N ? names[index] : "";
    }

    void serializePresentation(JsonObject object, const ContentPresentationConfig& presentation)
    {
        object["alignment"] = presentationName(presentation.alignment, AlignmentNames);
        object["overflow"] = presentationName(presentation.overflow, OverflowNames);
        object["scrollMode"] = presentationName(presentation.scrollMode, ScrollModeNames);
        object["scrollSpeed"] = presentation.scrollSpeed;
        object["scrollStartDelayMs"] = presentation.scrollStartDelayMs;
        object["scrollEndDelayMs"] = presentation.scrollEndDelayMs;
        object["scrollGapPixels"] = presentation.scrollGapPixels;
    }

    void serializeAppearance(JsonObject object, const ViewAppearanceConfig& config)
    {
        serializeColor(object, "foregroundColor", config.foregroundColor);
        object["foregroundBrightness"] = config.foregroundBrightness;
        serializeColor(object, "backgroundColor", config.backgroundColor);
        object["backgroundBrightness"] = config.backgroundBrightness;
        serializePresentation(object, config.presentation);
    }

    constexpr const char* BackgroundTypes[] = {"solid", "animated"};

    void serializePaint(JsonObject object, const AppearancePaint& paint)
    {
        serializeColor(object, "color", paint.color);
        object["brightness"] = paint.brightness;
    }

    void serializeBackground(JsonObject object, BackgroundType type, const AppearancePaint& solid,
                             const BackgroundAnimationConfig& config)
    {
        object["type"] = presentationName(type, BackgroundTypes);
        serializePaint(object["solid"].to<JsonObject>(), solid);
        auto animation = object["animation"].to<JsonObject>();
        const auto* effect = EffectRegistry::find(config.effect);
        animation["effect"] = effect ? effect->id : nullptr;
        serializeColor(animation, "primaryColor", config.primaryColor);
        serializeColor(animation, "secondaryColor", config.secondaryColor);
        animation["brightness"] = config.brightness;
        animation["speed"] = config.speed;
    }

    void serializeAppearance(JsonObject object, const NormalViewAppearanceConfig& config)
    {
        auto foreground = object["foreground"].to<JsonObject>();
        foreground["global"] = config.globalForeground;
        serializePaint(foreground, config.foregroundPaint());
        auto background = object["background"].to<JsonObject>();
        background["global"] = config.globalBackground;
        serializeBackground(background, config.backgroundType, config.backgroundPaint(), config.animation);
        serializePresentation(object, config.presentation);
    }

    constexpr struct
    {
        AuxAction action;
        const char* token;
    } AuxActionTokens[] = {
        {AuxAction::None, "none"},
        {AuxAction::NextView, "nextView"},
        {AuxAction::PreviousView, "previousView"},
        {AuxAction::SelectView, "selectView"},
        {AuxAction::ToggleDisplay, "toggleDisplay"},
        {AuxAction::ToggleAutomaticCycling, "toggleAutomaticCycling"},
        {AuxAction::ToggleBrightnessMode, "toggleBrightnessMode"},
        {AuxAction::IncreaseBrightness, "increaseBrightness"},
        {AuxAction::DecreaseBrightness, "decreaseBrightness"},
        {AuxAction::ToggleBackgroundEffects, "toggleBackgroundEffects"},
        {AuxAction::RefreshWeather, "refreshWeather"},
        {AuxAction::Restart, "restart"},
        {AuxAction::LedMatrixTest, "ledMatrixTest"}
    };

    const char* serializeAuxAction(AuxAction action)
    {
        for (const auto& entry : AuxActionTokens)
        {
            if (entry.action == action)
                return entry.token;
        }
        return nullptr;
    }

    void serializeAuxAssignment(JsonObject object, const AuxActionAssignment& assignment)
    {
        object["action"] = serializeAuxAction(assignment.action);
        object["viewId"] = assignment.viewId;
    }

    void serializeAux(JsonObject object, const AuxButtonConfig& config)
    {
        serializeAuxAssignment(object["shortPress"].to<JsonObject>(), config.shortPress);
        serializeAuxAssignment(object["longPress"].to<JsonObject>(), config.longPress);
        serializeAuxAssignment(object["doublePress"].to<JsonObject>(), config.doublePress);
    }

    constexpr const char* ViewModeNames[] = {"auto", "manual", "off"};

    const char* serializeViewMode(ViewMode mode)
    {
        return validViewMode(mode) ? ViewModeNames[static_cast<uint8_t>(mode)] : nullptr;
    }

    constexpr const char* ViewDurationNames[] = {"timed", "content", "extended"};

    void serializeViewDuration(JsonObject object, const ViewDurationConfig& duration)
    {
        const auto policy = static_cast<uint8_t>(duration.policy);
        object["durationPolicy"] = policy < sizeof(ViewDurationNames) / sizeof(ViewDurationNames[0])
            ? ViewDurationNames[policy] : nullptr;
        object["minimumDurationMs"] = duration.minimumDurationMs;
        object["maximumDurationMs"] = duration.maximumDurationMs;
    }

    void serializeTimeView(
        JsonObject object,
        const TimeViewConfig& config)
    {
        serializeAppearance(object["appearance"].to<JsonObject>(), config.appearance);
        object["mode"] = serializeViewMode(config.mode);
        serializeViewDuration(object, config.duration);

        object["blinkColon"] =
            config.blinkColon;
    }

    void serializeDateView(
        JsonObject object,
        const DateViewConfig& config)
    {
        serializeAppearance(object["appearance"].to<JsonObject>(), config.appearance);
        object["mode"] = serializeViewMode(config.mode);
        serializeViewDuration(object, config.duration);

    }

    void serializeTemperatureView(
        JsonObject object,
        const TemperatureViewConfig& config)
    {
        serializeAppearance(object["appearance"].to<JsonObject>(), config.appearance);
        object["mode"] = serializeViewMode(config.mode);
        serializeViewDuration(object, config.duration);
        object["foregroundMode"] = config.foreground.temperatureDependent ? "temperature" : "fixed";
        auto gradient = object["temperatureGradient"].to<JsonArray>();
        for (const auto& anchor : config.foreground.anchors)
        {
            auto entry = gradient.add<JsonObject>();
            entry["thresholdCelsius"] = anchor.tenthsC / 10.0;
            serializeColor(entry, "color", anchor.color);
        }

        object["showIcon"] =
            config.showIcon;
    }

    void serializeTextView(
        JsonObject object,
        const TextViewConfig& config)
    {
        object["text"] = config.text;

        serializeAppearance(object["appearance"].to<JsonObject>(), config.appearance);
        object["mode"] = serializeViewMode(config.mode);
        serializeViewDuration(object, config.duration);
    }

    void serializeViews(
        JsonObject object,
        const ViewsConfig& config,
        uint16_t schemaVersion)
    {
        serializeTimeView(
            object["time"].to<JsonObject>(),
            config.time
        );

        serializeDateView(
            object["date"].to<JsonObject>(),
            config.date
        );

        serializeTemperatureView(
            object["indoor"].to<JsonObject>(),
            config.indoor
        );

        serializeTemperatureView(
            object["outdoor"].to<JsonObject>(),
            config.outdoor
        );

        const auto weather = [&](const char* id, const WeatherViewConfig& view)
        {
            auto target = object[id].to<JsonObject>();
            serializeAppearance(target["appearance"].to<JsonObject>(), view.appearance);
            target["mode"] = serializeViewMode(view.mode);
            serializeViewDuration(target, view.duration);
        };
        weather("humidity", config.humidity);
        weather("pressure", config.pressure);

        serializeTextView(
            object["text"].to<JsonObject>(),
            config.text
        );

        if (schemaVersion >= 23)
        {
            auto copyright = object["copyright"].to<JsonObject>();
            if (schemaVersion >= 24)
                copyright["text"] = config.copyright.text;
            serializeAppearance(copyright["appearance"].to<JsonObject>(), config.copyright.appearance);
            copyright["mode"] = serializeViewMode(config.copyright.mode);
            serializeViewDuration(copyright, config.copyright.duration);
        }
    }

    // --------------------------------------------------
    // Display configuration
    // --------------------------------------------------

    void serializeDisplay(
        JsonObject object,
        const DisplayConfig& config,
        uint16_t schemaVersion)
    {
        object["manualViewTimeoutMs"] = config.manualViewTimeoutMs;
        object["pressureUnit"] = config.pressureUnit == PressureUnit::InHg ? "inHg" : "hPa";
        object["temperatureUnit"] = serializeTemperatureUnit(config.temperatureUnit);
        object["use24HourFormat"] = config.use24HourFormat;
        object["dateFormat"] = serializeDateFormat(config.dateFormat);

        serializeBrightness(
            object["brightness"].to<JsonObject>(),
            config.brightness,
            schemaVersion
        );

        auto appearance = object["appearance"].to<JsonObject>();
        auto foreground = appearance["foreground"].to<JsonObject>();
        foreground["enabled"] = config.appearance.foregroundEnabled;
        serializePaint(foreground, config.appearance.foreground);
        auto background = appearance["background"].to<JsonObject>();
        background["enabled"] = config.appearance.backgroundEnabled;
        serializeBackground(background, config.appearance.backgroundType, config.appearance.solid,
                            config.appearance.animation);

        auto overlays = object["overlays"].to<JsonObject>();
        auto overlay = overlays["brightness"].to<JsonObject>();
        overlay["durationMs"] = config.overlays.brightness.durationMs;
        serializeAppearance(overlay["appearance"].to<JsonObject>(), config.overlays.brightness.appearance);

        auto settingsMenu = overlays["settings"].to<JsonObject>();
        settingsMenu["inactivityTimeoutMs"] = config.overlays.settings.inactivityTimeoutMs;
        serializeColor(settingsMenu, "editingForegroundColor", config.overlays.settings.editingForegroundColor);
        serializeAppearance(settingsMenu["appearance"].to<JsonObject>(), config.overlays.settings.appearance);

        serializeSequence(
            object["sequence"].to<JsonArray>(),
            config.sequence
        );

        serializeViews(
            object["views"].to<JsonObject>(),
            config.views,
            schemaVersion
        );
    }

    // --------------------------------------------------
    // JSON deserialization helpers
    // --------------------------------------------------

    void makePropertyPath(
        char* output,
        size_t outputSize,
        const char* parent,
        const char* property)
    {
        if (parent == nullptr || parent[0] == '\0')
        {
            snprintf(
                output,
                outputSize,
                "%s",
                property
            );
        }
        else
        {
            snprintf(
                output,
                outputSize,
                "%s.%s",
                parent,
                property
            );
        }
    }

    void makeArrayPath(
        char* output,
        size_t outputSize,
        const char* parent,
        size_t index)
    {
        if (outputSize == 0)
        {
            return;
        }

        char suffix[24];

        const int suffixLength = snprintf(
            suffix,
            sizeof(suffix),
            "[%u]",
            static_cast<unsigned>(index)
        );

        if (suffixLength < 0 ||
            static_cast<size_t>(suffixLength) >= sizeof(suffix) ||
            static_cast<size_t>(suffixLength) >= outputSize)
        {
            output[0] = '\0';
            return;
        }

        const size_t suffixSize =
            static_cast<size_t>(suffixLength);

        const size_t maxParentLength =
            outputSize - suffixSize - 1;

        const size_t parentLength =
            strnlen(parent, maxParentLength);

        memcpy(output, parent, parentLength);

        memcpy(
            output + parentLength,
            suffix,
            suffixSize + 1
        );
    }

    // --------------------------------------------------
    // Object property validation
    // --------------------------------------------------

    template<size_t N>
    bool validateProperties(
        JsonObjectConst object,
        const char* path,
        const char* const (&properties)[N],
        ValidationResult& result)
    {
        bool valid = true;

        char propertyPath[
            ConfigurationLimits::MaxValidationPathLength + 1
        ];

        // Check for missing required properties.

        for (size_t i = 0; i < N; ++i)
        {
            if (!object[properties[i]].isUnbound())
            {
                continue;
            }

            makePropertyPath(
                propertyPath,
                sizeof(propertyPath),
                path,
                properties[i]
            );

            result.addError(
                ValidationErrorCode::MissingProperty,
                propertyPath,
                "Required JSON property is missing"
            );

            valid = false;
        }

        // Check for unknown properties.

        for (JsonPairConst pair : object)
        {
            const auto key = pair.key();

            bool known = false;

            for (size_t i = 0; i < N; ++i)
            {
                if (key.size() == std::strlen(properties[i]) &&
                    std::memcmp(key.c_str(), properties[i], key.size()) == 0)
                {
                    known = true;
                    break;
                }
            }

            if (!known)
            {
                makePropertyPath(
                    propertyPath,
                    sizeof(propertyPath),
                    path,
                    key.c_str()
                );

                result.addError(
                    ValidationErrorCode::UnknownProperty,
                    propertyPath,
                    "Unknown JSON property"
                );

                valid = false;
            }
        }

        return valid;
    }

    // --------------------------------------------------
    // Object and array readers
    // --------------------------------------------------

    bool readObject(
        JsonVariantConst value,
        const char* path,
        JsonObjectConst& output,
        ValidationResult& result)
    {
        if (!value.is<JsonObjectConst>())
        {
            result.addError(
                ValidationErrorCode::InvalidType,
                path,
                "Expected a JSON object"
            );

            return false;
        }

        output = value.as<JsonObjectConst>();

        return true;
    }

    bool readArray(
        JsonVariantConst value,
        const char* path,
        JsonArrayConst& output,
        size_t minimumCount,
        size_t maximumCount,
        ValidationResult& result)
    {
        if (!value.is<JsonArrayConst>())
        {
            result.addError(
                ValidationErrorCode::InvalidType,
                path,
                "Expected a JSON array"
            );

            return false;
        }

        JsonArrayConst array =
            value.as<JsonArrayConst>();

        if (array.size() < minimumCount ||
            array.size() > maximumCount)
        {
            result.addError(
                ValidationErrorCode::InvalidArrayCount,
                path,
                "JSON array length is outside allowed bounds"
            );

            return false;
        }

        output = array;

        return true;
    }

    // --------------------------------------------------
    // Boolean reader
    // --------------------------------------------------

    bool readBoolean(
        JsonVariantConst value,
        const char* path,
        bool& output,
        ValidationResult& result)
    {
        if (!value.is<bool>())
        {
            result.addError(
                ValidationErrorCode::InvalidType,
                path,
                "Expected a JSON boolean"
            );

            return false;
        }

        output = value.as<bool>();

        return true;
    }

    // --------------------------------------------------
    // Unsigned integer reader
    // --------------------------------------------------

    template<typename T>
    bool readUnsigned(
        JsonVariantConst value,
        const char* path,
        T& output,
        ValidationResult& result)
    {
        static_assert(
            std::is_integral<T>::value &&
            std::is_unsigned<T>::value &&
            !std::is_same<T, bool>::value,
            "Unsigned integer type required"
        );

        if (!value.is<uint64_t>())
        {
            if (value.is<int64_t>() &&
                value.as<int64_t>() < 0)
            {
                result.addError(
                    ValidationErrorCode::ValueOutOfRange,
                    path,
                    "Negative value is not allowed"
                );
            }
            else
            {
                result.addError(
                    ValidationErrorCode::InvalidType,
                    path,
                    "Expected an unsigned JSON integer"
                );
            }

            return false;
        }

        const uint64_t number =
            value.as<uint64_t>();

        if (number >
            static_cast<uint64_t>(
                std::numeric_limits<T>::max()))
        {
            result.addError(
                ValidationErrorCode::ValueOutOfRange,
                path,
                "Integer exceeds destination type range"
            );

            return false;
        }

        output = static_cast<T>(number);

        return true;
    }

    // --------------------------------------------------
    // Floating-point reader
    // --------------------------------------------------

    bool readFloat(
        JsonVariantConst value,
        const char* path,
        float& output,
        ValidationResult& result)
    {
        if (!value.is<double>() || value.is<bool>())
        {
            result.addError(
                ValidationErrorCode::InvalidType,
                path,
                "Expected a JSON number"
            );

            return false;
        }

        const double number = value.as<double>();

        if (!std::isfinite(number) ||
            number > std::numeric_limits<float>::max() ||
            number < -std::numeric_limits<float>::max())
        {
            result.addError(
                ValidationErrorCode::ValueOutOfRange,
                path,
                "Number exceeds floating-point range"
            );

            return false;
        }

        output = static_cast<float>(number);

        return true;
    }

    // --------------------------------------------------
    // Bounded string reader
    // --------------------------------------------------

    template<size_t N>
    bool readString(
        JsonVariantConst value,
        const char* path,
        char (&output)[N],
        ValidationResult& result)
    {
        if (!value.is<const char*>())
        {
            result.addError(
                ValidationErrorCode::InvalidType,
                path,
                "Expected a JSON string"
            );

            return false;
        }

        const JsonString string =
            value.as<JsonString>();

        const char* text = string.c_str();

        const size_t length = string.size();

        if (text == nullptr || length >= N)
        {
            result.addError(
                ValidationErrorCode::InvalidString,
                path,
                "String exceeds destination capacity"
            );

            return false;
        }

        // Reject embedded null characters.

        if (memchr(text, '\0', length) != nullptr)
        {
            result.addError(
                ValidationErrorCode::InvalidString,
                path,
                "Embedded null character is not allowed"
            );

            return false;
        }

        memset(output, 0, N);

        memcpy(output, text, length);

        return true;
    }

    // --------------------------------------------------
    // RGBW color reader
    // --------------------------------------------------

    bool readColor(
        JsonVariantConst value,
        const char* path,
        MatrixColor& output,
        ValidationResult& result)
    {
        ConfigurationColor::Text text;
        if (!readString(value, path, text, result))
            return false;
        if (ConfigurationColor::parse(text, output))
            return true;

        result.addError(ValidationErrorCode::InvalidValue, path,
                        "Expected a named color or #RRGGBBWW");
        return false;
    }

    // --------------------------------------------------
    // Enum readers
    // --------------------------------------------------

    bool readBrightnessMode(
        JsonVariantConst value,
        const char* path,
        BrightnessMode& output,
        ValidationResult& result)
    {
        char text[16];

        if (!readString(value, path, text, result))
        {
            return false;
        }

        if (strcmp(text, "manual") == 0)
        {
            output = BrightnessMode::Manual;
            return true;
        }

        if (strcmp(text, "automatic") == 0)
        {
            output = BrightnessMode::Automatic;
            return true;
        }

        result.addError(
            ValidationErrorCode::InvalidEnumValue,
            path,
            "Expected manual or automatic"
        );

        return false;
    }

    bool readDateFormat(
        JsonVariantConst value,
        const char* path,
        DateFormat& output,
        ValidationResult& result)
    {
        char text[16];

        if (!readString(value, path, text, result))
        {
            return false;
        }

        if (strcmp(text, "dayMonth") == 0)
        {
            output = DateFormat::DayMonth;
            return true;
        }

        if (strcmp(text, "monthDay") == 0)
        {
            output = DateFormat::MonthDay;
            return true;
        }

        result.addError(
            ValidationErrorCode::InvalidEnumValue,
            path,
            "Expected dayMonth or monthDay"
        );

        return false;
    }

    bool readTemperatureUnit(
        JsonVariantConst value,
        const char* path,
        TemperatureUnit& output,
        ValidationResult& result)
    {
        char text[16];

        if (!readString(value, path, text, result))
        {
            return false;
        }

        if (strcmp(text, "celsius") == 0)
        {
            output = TemperatureUnit::Celsius;
            return true;
        }

        if (strcmp(text, "fahrenheit") == 0)
        {
            output = TemperatureUnit::Fahrenheit;
            return true;
        }

        result.addError(
            ValidationErrorCode::InvalidEnumValue,
            path,
            "Expected celsius or fahrenheit"
        );

        return false;
    }

    bool readPressureUnit(
        JsonVariantConst value,
        const char* path,
        PressureUnit& output,
        ValidationResult& result)
    {
        char text[16];

        if (!readString(value, path, text, result))
        {
            return false;
        }

        if (strcmp(text, "hPa") == 0)
        {
            output = PressureUnit::HPa;
            return true;
        }

        if (strcmp(text, "inHg") == 0)
        {
            output = PressureUnit::InHg;
            return true;
        }

        result.addError(
            ValidationErrorCode::InvalidEnumValue,
            path,
            "Expected hPa or inHg"
        );

        return false;
    }


    // --------------------------------------------------
    // JSON property reader
    // --------------------------------------------------

    template<typename T, typename Reader>
    bool readProperty(
        JsonObjectConst object,
        const char* parentPath,
        const char* property,
        T& output,
        ValidationResult& result,
        Reader reader)
    {
        char path[
            ConfigurationLimits::MaxValidationPathLength + 1
        ];

        makePropertyPath(
            path,
            sizeof(path),
            parentPath,
            property
        );

        return reader(
            object[property],
            path,
            output,
            result
        );
    }

    // --------------------------------------------------
    // AUX configuration deserialization
    // --------------------------------------------------

    bool readAuxAction(JsonVariantConst value, const char* path, AuxAction& action,
                       ValidationResult& result)
    {
        if (!value.is<const char*>())
        {
            result.addError(ValidationErrorCode::InvalidType, path, "Expected a JSON string");
            return false;
        }

        const auto text = value.as<JsonString>();
        for (const auto& entry : AuxActionTokens)
        {
            if (text.size() == std::strlen(entry.token) &&
                std::memcmp(text.c_str(), entry.token, text.size()) == 0)
            {
                action = entry.action;
                return true;
            }
        }

        result.addError(ValidationErrorCode::InvalidEnumValue, path, "Unsupported AUX action");
        return false;
    }

    bool deserializeAuxAssignment(JsonVariantConst value, const char* path,
                                  AuxActionAssignment& assignment, ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* properties[] = {"action", "viewId"};
        if (!readObject(value, path, object, result) ||
            !validateProperties(object, path, properties, result))
            return false;

        bool valid = readProperty(object, path, "action", assignment.action, result, readAuxAction);
        valid &= readProperty(object, path, "viewId", assignment.viewId, result,
                              readString<sizeof(assignment.viewId)>);
        return valid;
    }

    bool deserializeAux(JsonVariantConst value, const char* path,
                        AuxButtonConfig& config, ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* properties[] = {"shortPress", "longPress", "doublePress"};
        if (!readObject(value, path, object, result) ||
            !validateProperties(object, path, properties, result))
            return false;

        bool valid = readProperty(object, path, "shortPress", config.shortPress, result, deserializeAuxAssignment);
        valid &= readProperty(object, path, "longPress", config.longPress, result, deserializeAuxAssignment);
        valid &= readProperty(object, path, "doublePress", config.doublePress, result, deserializeAuxAssignment);
        return valid;
    }

    // --------------------------------------------------
    // Device configuration deserialization
    // --------------------------------------------------

    template<bool Legacy>
    bool deserializeLocation(JsonVariantConst value, const char* path,
                             LocationConfig& config, ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* term = Legacy ? "postalCode" : "searchTerm";
        constexpr const char* properties[] = {"countryCode", term, "name", "latitude", "longitude"};
        if (!readObject(value, path, object, result) ||
            !validateProperties(object, path, properties, result))
            return false;

        bool valid = readProperty(object, path, "countryCode", config.countryCode,
                                  result, readString<sizeof(config.countryCode)>);
        valid &= readProperty(object, path, term, config.searchTerm,
                              result, readString<sizeof(config.searchTerm)>);
        valid &= readProperty(object, path, "name", config.name,
                              result, readString<sizeof(config.name)>);

        const auto latitude = object["latitude"];
        const auto longitude = object["longitude"];
        if (latitude.isNull() && longitude.isNull())
        {
            config.latitude = config.longitude = 0;
            config.resolved = false;
        }
        else if (latitude.is<double>() && longitude.is<double>() &&
                 !latitude.is<bool>() && !longitude.is<bool>() &&
                 validCoordinates(latitude.as<double>(), longitude.as<double>()))
        {
            config.latitude = latitude.as<double>();
            config.longitude = longitude.as<double>();
            config.resolved = true;
        }
        else
        {
            result.addError(ValidationErrorCode::InvalidType, path,
                            "Expected two null coordinates or two valid geographical numbers");
            valid = false;
        }
        return valid;
    }

    bool deserializeWeather(JsonVariantConst value, const char* path,
                            WeatherConfig& config, ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* properties[] = {"enabled", "provider", "updateIntervalMs",
            "retryIntervalMs", "requestTimeoutMs", "staleTimeoutMs"};
        if (!readObject(value, path, object, result) ||
            !validateProperties(object, path, properties, result))
            return false;

        bool valid = readProperty(object, path, "enabled", config.enabled, result, readBoolean);
        const auto provider = object["provider"].as<JsonString>();
        if (provider.size() != 9 || memcmp(provider.c_str(), "openMeteo", 9) != 0)
        {
            result.addError(ValidationErrorCode::InvalidEnumValue, "services.weather.provider",
                            "Expected openMeteo");
            valid = false;
        }
        valid &= readProperty(object, path, "updateIntervalMs", config.updateIntervalMs,
                              result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, "retryIntervalMs", config.retryIntervalMs,
                              result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, "requestTimeoutMs", config.requestTimeoutMs,
                              result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, "staleTimeoutMs", config.staleTimeoutMs,
                              result, readUnsigned<uint32_t>);
        return valid;
    }

    bool deserializeDevice(
        JsonVariantConst value,
        const char* path,
        DeviceConfig& config,
        ValidationResult& result,
        uint16_t schemaVersion)
    {
        const bool legacy = schemaVersion == 1;
        JsonObjectConst object;

        if (!readObject(value, path, object, result))
        {
            return false;
        }

        static constexpr const char* properties[] =
        {
            "name"
        };

        constexpr const char* currentProperties[] = {"name", "location"};
        if (!(legacy ? validateProperties(object, path, properties, result)
                     : validateProperties(object, path, currentProperties, result)))
            return false;


        bool valid = readProperty(
            object,
            path,
            "name",
            config.name,
            result,
            readString<sizeof(config.name)>
        );
        if (!legacy)
            valid &= readProperty(object, path, "location", config.location, result,
                                  schemaVersion < 17 ? deserializeLocation<true> : deserializeLocation<false>);
        return valid;
    }

    // --------------------------------------------------
    // Wi-Fi configuration deserialization
    // --------------------------------------------------

    template<bool Legacy>
    bool deserializeWiFi(
        JsonVariantConst value,
        const char* path,
        WiFiConfig& config,
        ValidationResult& result)
    {
        JsonObjectConst object;

        if (!readObject(value, path, object, result))
        {
            return false;
        }

        constexpr const char* properties[] =
            {"enabled", "connectionTimeoutMs", "reconnectDelayMs", "pollIntervalMs"};
        constexpr const char* legacyProperties[] =
            {"enabled", "ssid", "channel", "connectionTimeoutMs", "reconnectDelayMs", "pollIntervalMs"};
        if (!(Legacy ? validateProperties(object, path, legacyProperties, result)
                     : validateProperties(object, path, properties, result)))
            return false;

        bool valid = readProperty(object, path, "enabled", config.enabled, result, readBoolean);

        valid &= readProperty(
            object, path,
            "connectionTimeoutMs",
            config.connectionTimeoutMs,
            result,
            readUnsigned<uint32_t>
        );

        valid &= readProperty(
            object, path,
            "reconnectDelayMs",
            config.reconnectDelayMs,
            result,
            readUnsigned<uint32_t>
        );

        valid &= readProperty(
            object, path,
            "pollIntervalMs",
            config.pollIntervalMs,
            result,
            readUnsigned<uint32_t>
        );

        return valid;
    }

    // --------------------------------------------------
    // DateTime configuration deserialization
    // --------------------------------------------------

    bool deserializeDateTime(
        JsonVariantConst value,
        const char* path,
        DateTimeConfig& config,
        ValidationResult& result)
    {
        JsonObjectConst object;

        if (!readObject(value, path, object, result))
        {
            return false;
        }

        static constexpr const char* properties[] =
        {
            "timezone",
            "ntpServers",
            "syncIntervalMs"
        };

        if (!validateProperties(
                object, path, properties, result))
        {
            return false;
        }

        bool valid = true;

        valid &= readProperty(
            object, path,
            "timezone",
            config.timezone,
            result,
            readString<sizeof(config.timezone)>
        );

        valid &= readProperty(
            object, path,
            "syncIntervalMs",
            config.syncIntervalMs,
            result,
            readUnsigned<uint32_t>
        );

        // NTP server array.

        char arrayPath[
            ConfigurationLimits::MaxValidationPathLength + 1
        ];

        makePropertyPath(
            arrayPath,
            sizeof(arrayPath),
            path,
            "ntpServers"
        );

        JsonArrayConst servers;

        if (!readArray(
                object["ntpServers"],
                arrayPath,
                servers,
                ConfigurationLimits::MaxNtpServers,
                ConfigurationLimits::MaxNtpServers,
                result))
        {
            return false;
        }

        char entryPath[
            ConfigurationLimits::MaxValidationPathLength + 1
        ];

        for (size_t i = 0; i < servers.size(); ++i)
        {
            makeArrayPath(
                entryPath,
                sizeof(entryPath),
                arrayPath,
                i
            );

            valid &= readString(
                servers[i],
                entryPath,
                config.ntpServers[i],
                result
            );
        }

        return valid;
    }

    // --------------------------------------------------
    // Ambient light configuration deserialization
    // --------------------------------------------------

    bool deserializeAmbientLight(JsonVariantConst value, const char* path,
                                 AmbientLightConfig& config, ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* fields[] = {
            "enabled", "sampleIntervalMs", "retryIntervalMs", "staleTimeoutMs", "failureThreshold"
        };
        if (!readObject(value, path, object, result) || !validateProperties(object, path, fields, result))
            return false;

        bool valid = readProperty(object, path, "enabled", config.enabled, result, readBoolean);
        valid &= readProperty(object, path, "sampleIntervalMs", config.sampleIntervalMs, result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, "retryIntervalMs", config.retryIntervalMs, result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, "staleTimeoutMs", config.staleTimeoutMs, result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, "failureThreshold", config.failureThreshold, result, readUnsigned<uint8_t>);
        return valid;
    }

    bool migrateAmbientLight(JsonVariantConst value, const char* path,
                             AmbientLightConfig& config, ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* fields[] = {"enabled", "pollIntervalMs", "smoothingTimeMs", "unavailableTimeoutMs"};
        if (!readObject(value, path, object, result) || !validateProperties(object, path, fields, result))
            return false;

        uint32_t poll = 0, unused = 0, timeout = 0;
        bool valid = readProperty(object, path, "enabled", config.enabled, result, readBoolean);
        valid &= readProperty(object, path, "pollIntervalMs", poll, result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, "smoothingTimeMs", unused, result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, "unavailableTimeoutMs", timeout, result, readUnsigned<uint32_t>);
        if (!valid)
            return false;
        if (!poll || timeout <= poll)
        {
            result.addError(ValidationErrorCode::ConflictingValues, path, "Invalid legacy ambient light timing");
            return false;
        }
        config.sampleIntervalMs = poll < AmbientLightConfig::ConversionTimeMs ? AmbientLightConfig::ConversionTimeMs : poll;
        if (config.staleTimeoutMs <= config.sampleIntervalMs)
            config.staleTimeoutMs = config.sampleIntervalMs + 1;
        return true;
    }

    bool deserializePresence(JsonVariantConst value, const char* path, PresenceConfig& config,
                             ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* fields[] = {"enabled", "retryIntervalMs", "staleTimeoutMs", "failureThreshold",
                                          "inactivityTimeoutMs", "inactiveMode", "dimBrightnessPercent"};
        if (!readObject(value, path, object, result) || !validateProperties(object, path, fields, result))
            return false;
        bool valid = readProperty(object, path, fields[0], config.enabled, result, readBoolean);
        valid &= readProperty(object, path, fields[1], config.retryIntervalMs, result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, fields[2], config.staleTimeoutMs, result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, fields[3], config.failureThreshold, result, readUnsigned<uint8_t>);
        valid &= readProperty(object, path, fields[4], config.inactivityTimeoutMs, result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, fields[5], config.inactiveMode, result,
            [](JsonVariantConst mode, const char* memberPath, PresenceInactiveMode& out, ValidationResult& errors)
            {
                const char* text = mode.as<const char*>();
                if (text && strcmp(text, "dimmed") == 0)
                    out = PresenceInactiveMode::Dimmed;
                else if (text && strcmp(text, "off") == 0)
                    out = PresenceInactiveMode::Off;
                else
                {
                    errors.addError(ValidationErrorCode::InvalidEnumValue, memberPath, "Expected dimmed or off");
                    return false;
                }
                return true;
            });
        valid &= readProperty(object, path, fields[6], config.dimBrightnessPercent, result, readUnsigned<uint8_t>);
        return valid;
    }

    bool deserializeTemperatureSensor(JsonVariantConst value, const char* path,
                                      TemperatureSensorConfig& config, ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* fields[] = {"enabled", "sampleIntervalMs", "retryIntervalMs",
                                          "staleTimeoutMs", "failureThreshold"};
        if (!readObject(value, path, object, result) || !validateProperties(object, path, fields, result))
            return false;
        bool valid = readProperty(object, path, fields[0], config.enabled, result, readBoolean);
        valid &= readProperty(object, path, fields[1], config.sampleIntervalMs, result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, fields[2], config.retryIntervalMs, result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, fields[3], config.staleTimeoutMs, result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, fields[4], config.failureThreshold, result, readUnsigned<uint8_t>);
        return valid;
    }

    template<uint8_t Version>
    bool deserializeSensors(JsonVariantConst value, const char* path,
                            SensorsConfig& config, ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* ambientOnly[] = {"ambientLight"};
        constexpr const char* legacy[] = {"ambientLight", "presence"};
        constexpr const char* fields[] = {"ambientLight", "presence", "temperature"};
        if (!readObject(value, path, object, result) ||
            !(Version < 13 ? validateProperties(object, path, ambientOnly, result) :
              Version < 15 ? validateProperties(object, path, legacy, result) :
                             validateProperties(object, path, fields, result)))
            return false;
        bool valid = readProperty(object, path, "ambientLight", config.ambientLight, result, deserializeAmbientLight);
        if constexpr (Version >= 13)
            valid &= readProperty(object, path, "presence", config.presence, result, deserializePresence);
        if constexpr (Version >= 15)
            valid &= readProperty(object, path, "temperature", config.temperature, result, deserializeTemperatureSensor);
        return valid;
    }

    bool migratePresence(JsonVariantConst value, const char* path, PresenceConfig& config,
                         ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* fields[] = {"enabled", "pollIntervalMs", "sensorAbsenceTimeoutSeconds",
                                          "unavailableTimeoutMs"};
        if (!readObject(value, path, object, result) || !validateProperties(object, path, fields, result))
            return false;
        uint32_t poll = 0, stale = 0;
        uint16_t timeout = 0;
        bool valid = readProperty(object, path, fields[0], config.enabled, result, readBoolean);
        valid &= readProperty(object, path, fields[1], poll, result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, fields[2], timeout, result, readUnsigned<uint16_t>);
        valid &= readProperty(object, path, fields[3], stale, result, readUnsigned<uint32_t>);
        if (valid && (!poll || stale <= poll))
        {
            result.addError(ValidationErrorCode::ConflictingValues, path, "Invalid legacy presence timing");
            return false;
        }
        return valid;
    }

    // --------------------------------------------------
    // Services configuration deserialization
    // --------------------------------------------------

    bool deserializeServices(
        JsonVariantConst value,
        const char* path,
        ServicesConfig& config,
        ValidationResult& result,
        uint16_t version, SensorsConfig& sensors)
    {
        JsonObjectConst object;

        if (!readObject(value, path, object, result))
        {
            return false;
        }

        static constexpr const char* properties[] =
        {
            "wifi",
            "dateTime",
            "ambientLight",
            "presence"
        };

        constexpr const char* weatherProperties[] = {"wifi", "dateTime", "ambientLight", "presence", "weather"};
        constexpr const char* oldProperties[] = {"wifi", "dateTime", "presence", "weather"};
        constexpr const char* currentProperties[] = {"wifi", "dateTime", "weather"};
        if (!(version == 1 ? validateProperties(object, path, properties, result) :
              version < 11 ? validateProperties(object, path, weatherProperties, result) :
              version < 13 ? validateProperties(object, path, oldProperties, result) :
                             validateProperties(object, path, currentProperties, result)))
            return false;


        bool valid = true;

        valid &= readProperty(
            object, path,
            "wifi",
            config.wifi,
            result,
            version < 18 ? deserializeWiFi<true> : deserializeWiFi<false>
        );

        valid &= readProperty(
            object, path,
            "dateTime",
            config.dateTime,
            result,
            deserializeDateTime
        );

        if (version < 11)
            valid &= readProperty(object, path, "ambientLight", sensors.ambientLight, result, migrateAmbientLight);

        if (version < 13)
            valid &= readProperty(object, path, "presence", sensors.presence, result, migratePresence);

        if (version > 1)
            valid &= readProperty(object, path, "weather", config.weather, result, deserializeWeather);
        return valid;
    }


    // --------------------------------------------------
    // Brightness curve point deserialization
    // --------------------------------------------------

    template<uint8_t Format>
    bool deserializeBrightness(JsonVariantConst value, const char* path,
                               BrightnessConfig& config, ValidationResult& result)
    {
        JsonObjectConst object;
        if (!readObject(value, path, object, result))
            return false;

        constexpr const char* oldManual[] = {"mode", "manualLevel", "minimumLevel",
            "maximumLevel", "fallbackLevel", "deadband", "transitionMs", "curve"};
        constexpr const char* oldPercent[] = {"mode", "manualPercent", "automaticCorrectionPercent",
            "minimumLevel", "maximumLevel", "fallbackLevel", "deadband", "transitionMs", "curve"};
        constexpr const char* beforeGamma[] = {"mode", "manualPercent", "automaticCorrectionPercent",
            "minBrightnessPercent", "maxBrightnessPercent", "fallbackBrightnessPercent",
            "filter", "hysteresis", "transitionMs", "curve"};
        constexpr const char* current[] = {"mode", "manualPercent", "automaticCorrectionPercent", "gammaTenths",
            "minBrightnessPercent", "maxBrightnessPercent", "fallbackBrightnessPercent",
            "filter", "hysteresis", "transitionMs", "curve"};
        if (!(Format == 0 ? validateProperties(object, path, oldManual, result) :
              Format == 1 ? validateProperties(object, path, oldPercent, result) :
               Format == 2 ? validateProperties(object, path, beforeGamma, result) :
                            validateProperties(object, path, current, result)))
            return false;

        bool valid = readProperty(object, path, "mode", config.mode, result, readBrightnessMode);
        valid &= readProperty(object, path, "transitionMs", config.transitionMs, result, readUnsigned<uint32_t>);
        if constexpr (Format == 0)
        {
            uint8_t level = 0;
            valid &= readProperty(object, path, "manualLevel", level, result, readUnsigned<uint8_t>);
            config.manualPercent = BrightnessAdjustment::manualPercent(level);
        }
        else
        {
            valid &= readProperty(object, path, "manualPercent", config.manualPercent, result, readUnsigned<uint8_t>);
            valid &= readProperty(object, path, "automaticCorrectionPercent", config.automaticCorrectionPercent,
                                  result, readUnsigned<uint8_t>);
        }

        if constexpr (Format >= 3)
        {
            valid &= readProperty(object, path, "gammaTenths", config.gammaTenths, result,
                [](JsonVariantConst value, const char* memberPath, uint8_t& gamma, ValidationResult& errors)
                {
                    if (!readUnsigned(value, memberPath, gamma, errors))
                        return false;
                    if (gamma < BrightnessConfig::MinGammaTenths || gamma > BrightnessConfig::MaxGammaTenths)
                    {
                        errors.addError(ValidationErrorCode::ValueOutOfRange, memberPath,
                                        "Gamma must be 10 to 30 tenths");
                        return false;
                    }
                    return true;
                });
        }
        else
            config.gammaTenths = BrightnessConfig::MinGammaTenths;

        uint8_t oldMin = 0, oldMax = 0, oldFallback = 0, oldDeadband = 0;
        if constexpr (Format < 2)
        {
            valid &= readProperty(object, path, "minimumLevel", oldMin, result, readUnsigned<uint8_t>);
            valid &= readProperty(object, path, "maximumLevel", oldMax, result, readUnsigned<uint8_t>);
            valid &= readProperty(object, path, "fallbackLevel", oldFallback, result, readUnsigned<uint8_t>);
            valid &= readProperty(object, path, "deadband", oldDeadband, result, readUnsigned<uint8_t>);
            if (valid && (oldMin > oldMax || oldFallback < oldMin || oldFallback > oldMax))
            {
                result.addError(ValidationErrorCode::ConflictingValues, path, "Invalid legacy brightness limits");
                valid = false;
            }
        }
        else
        {
            valid &= readProperty(object, path, "minBrightnessPercent", config.minBrightnessPercent,
                                  result, readUnsigned<uint8_t>);
            valid &= readProperty(object, path, "maxBrightnessPercent", config.maxBrightnessPercent,
                                  result, readUnsigned<uint8_t>);
            valid &= readProperty(object, path, "fallbackBrightnessPercent", config.fallbackBrightnessPercent,
                                  result, readUnsigned<uint8_t>);
            valid &= readProperty(object, path, "filter", config.filter, result,
                [](JsonVariantConst value, const char* memberPath, BrightnessConfig::Filter& filter,
                   ValidationResult& errors)
                {
                    JsonObjectConst fields;
                    constexpr const char* names[] = {"riseTimeConstantMs", "fallTimeConstantMs"};
                    if (!readObject(value, memberPath, fields, errors) ||
                        !validateProperties(fields, memberPath, names, errors))
                        return false;
                    bool valid = readProperty(fields, memberPath, names[0], filter.riseTimeConstantMs,
                                              errors, readUnsigned<uint32_t>);
                    valid &= readProperty(fields, memberPath, names[1], filter.fallTimeConstantMs,
                                          errors, readUnsigned<uint32_t>);
                    return valid;
                });
            valid &= readProperty(object, path, "hysteresis", config.hysteresis, result,
                [](JsonVariantConst value, const char* memberPath, BrightnessConfig::Hysteresis& hysteresis,
                   ValidationResult& errors)
                {
                    JsonObjectConst fields;
                    constexpr const char* names[] = {"absoluteLevels", "relativePercent"};
                    if (!readObject(value, memberPath, fields, errors) ||
                        !validateProperties(fields, memberPath, names, errors))
                        return false;
                    bool valid = readProperty(fields, memberPath, names[0], hysteresis.absoluteLevels,
                                              errors, readUnsigned<uint8_t>);
                    valid &= readProperty(fields, memberPath, names[1], hysteresis.relativePercent,
                                          errors, readUnsigned<uint8_t>);
                    return valid;
                });
        }

        char arrayPath[ConfigurationLimits::MaxValidationPathLength + 1];
        makePropertyPath(arrayPath, sizeof(arrayPath), path, "curve");
        JsonArrayConst curve;
        if (!readArray(object["curve"], arrayPath, curve, 2,
                       ConfigurationLimits::MaxBrightnessCurvePoints, result))
            return false;

        if constexpr (Format >= 2)
        {
            config.curvePointCount = static_cast<uint8_t>(curve.size());
            for (auto& point : config.curve)
                point = {};
        }
        BrightnessCurvePoint previous{};
        for (size_t i = 0; i < curve.size(); ++i)
        {
            char entryPath[ConfigurationLimits::MaxValidationPathLength + 1];
            makeArrayPath(entryPath, sizeof(entryPath), arrayPath, i);
            JsonObjectConst point;
            constexpr const char* names[] = {"lux", Format < 2 ? "level" : "brightnessPercent"};
            if (!readObject(curve[i], entryPath, point, result) || !validateProperties(point, entryPath, names, result))
            {
                valid = false;
                continue;
            }
            BrightnessCurvePoint parsed{};
            bool pointValid = readProperty(point, entryPath, names[0], parsed.lux, result, readFloat);
            pointValid &= readProperty(point, entryPath, names[1], parsed.brightnessPercent, result, readUnsigned<uint8_t>);
            if constexpr (Format < 2)
            {
                if (pointValid && (parsed.lux < 0 || (i && (parsed.lux <= previous.lux ||
                    parsed.brightnessPercent < previous.brightnessPercent))))
                {
                    result.addError(ValidationErrorCode::InvalidOrdering, entryPath, "Invalid legacy brightness curve");
                    pointValid = false;
                }
                previous = parsed;
            }
            else
                config.curve[i] = parsed;
            valid &= pointValid;
        }
        return valid;
    }

    // --------------------------------------------------
    // Presence dimming deserialization
    // --------------------------------------------------

    bool deserializePresenceDimming(
        JsonVariantConst value,
        const char* path,
        PresenceDimmingConfig& config,
        ValidationResult& result)
    {
        JsonObjectConst object;

        if (!readObject(value, path, object, result))
        {
            return false;
        }

        static constexpr const char* properties[] =
        {
            "enabled",
            "timeoutMs",
            "brightnessPercent"
        };

        if (!validateProperties(
                object, path, properties, result))
        {
            return false;
        }

        bool valid = true;

        valid &= readProperty(
            object, path, "enabled",
            config.enabled, result, readBoolean
        );

        valid &= readProperty(
            object, path, "timeoutMs",
            config.timeoutMs, result,
            readUnsigned<uint32_t>
        );

        valid &= readProperty(
            object, path, "brightnessPercent",
            config.brightnessPercent, result,
            readUnsigned<uint8_t>
        );

        return valid;
    }

    // --------------------------------------------------
    // Presence switch-off deserialization
    // --------------------------------------------------

    bool deserializePresenceSwitchOff(
        JsonVariantConst value,
        const char* path,
        PresenceSwitchOffConfig& config,
        ValidationResult& result)
    {
        JsonObjectConst object;

        if (!readObject(value, path, object, result))
        {
            return false;
        }

        static constexpr const char* properties[] =
        {
            "enabled",
            "timeoutMs"
        };

        if (!validateProperties(
                object, path, properties, result))
        {
            return false;
        }

        bool valid = true;

        valid &= readProperty(
            object, path, "enabled",
            config.enabled, result, readBoolean
        );

        valid &= readProperty(
            object, path, "timeoutMs",
            config.timeoutMs, result,
            readUnsigned<uint32_t>
        );

        return valid;
    }

    // --------------------------------------------------
    // Display presence configuration deserialization
    // --------------------------------------------------

    bool deserializeDisplayPresence(
        JsonVariantConst value,
        const char* path,
        DisplayPresenceConfig& config,
        ValidationResult& result)
    {
        JsonObjectConst object;

        if (!readObject(value, path, object, result))
        {
            return false;
        }

        static constexpr const char* properties[] =
        {
            "enabled",
            "dimming",
            "switchOff"
        };

        if (!validateProperties(
                object, path, properties, result))
        {
            return false;
        }

        bool valid = true;

        valid &= readProperty(
            object, path, "enabled",
            config.enabled, result, readBoolean
        );

        valid &= readProperty(
            object, path, "dimming",
            config.dimming, result,
            deserializePresenceDimming
        );

        valid &= readProperty(
            object, path, "switchOff",
            config.switchOff, result,
            deserializePresenceSwitchOff
        );

        return valid;
    }

    // --------------------------------------------------
    // Display sequence entry deserialization
    // --------------------------------------------------

    template<bool Legacy>
    bool deserializeSequenceEntry(
        JsonVariantConst value,
        const char* path,
        DisplaySequenceEntryConfig& config,
        ValidationResult& result)
    {
        JsonObjectConst object;

        if (!readObject(value, path, object, result))
        {
            return false;
        }

        constexpr const char* legacy[] = {"id", "durationMs", "enabled"};
        constexpr const char* current[] = {"id", "durationMs"};
        if (!(Legacy ? validateProperties(object, path, legacy, result) :
                       validateProperties(object, path, current, result)))
            return false;

        bool valid = true;

        valid &= readProperty(
            object, path, "id",
            config.id, result,
            readString<sizeof(config.id)>
        );

        if constexpr (Legacy)
        {
            bool enabled = false;
            valid &= readProperty(object, path, "enabled", enabled, result, readBoolean);
        }

        valid &= readProperty(
            object, path, "durationMs",
            config.durationMs, result,
            readUnsigned<uint32_t>
        );

        return valid;
    }

    // --------------------------------------------------
    // Display sequence deserialization
    // --------------------------------------------------

    template<bool Legacy, size_t Capacity = ConfigurationLimits::LegacyDisplaySequenceEntries>
    bool deserializeSequence(
        JsonVariantConst value,
        const char* path,
        DisplaySequenceConfig& config,
        ValidationResult& result)
    {
        JsonArrayConst array;

        if (!readArray(
                value,
                path,
                array,
                1,
                Capacity,
                result))
        {
            return false;
        }

        config.entryCount =
            static_cast<uint8_t>(array.size());

        // Clear unused entries inherited from defaults.

        for (auto& entry : config.entries)
        {
            entry = DisplaySequenceEntryConfig{};
        }

        bool valid = true;

        char entryPath[
            ConfigurationLimits::MaxValidationPathLength + 1
        ];

        for (size_t i = 0; i < array.size(); ++i)
        {
            makeArrayPath(
                entryPath,
                sizeof(entryPath),
                path,
                i
            );

            valid &= deserializeSequenceEntry<Legacy>(
                array[i],
                entryPath,
                config.entries[i],
                result
            );
        }

        return valid;
    }

    template<typename Enum, size_t N>
    bool readPresentationEnum(JsonVariantConst value, const char* path, Enum& output,
                              ValidationResult& result, const char* const (&names)[N])
    {
        if (!value.is<const char*>())
        {
            result.addError(ValidationErrorCode::InvalidType, path, "Expected a JSON string");
            return false;
        }

        const auto text = value.as<JsonString>();
        for (size_t i = 0; i < N; ++i)
        {
            if (text.size() == std::strlen(names[i]) &&
                std::memcmp(text.c_str(), names[i], text.size()) == 0)
            {
                output = static_cast<Enum>(i);
                return true;
            }
        }

        result.addError(ValidationErrorCode::InvalidEnumValue, path, "Unsupported presentation value");
        return false;
    }

    bool deserializePresentation(JsonObjectConst object, const char* path,
                                 ContentPresentationConfig& config, ValidationResult& result)
    {
        bool valid = readProperty(object, path, "alignment", config.alignment, result,
            [](auto value, auto field, auto& output, auto& validation)
            { return readPresentationEnum(value, field, output, validation, AlignmentNames); });
        valid &= readProperty(object, path, "overflow", config.overflow, result,
            [](auto value, auto field, auto& output, auto& validation)
            { return readPresentationEnum(value, field, output, validation, OverflowNames); });
        valid &= readProperty(object, path, "scrollMode", config.scrollMode, result,
            [](auto value, auto field, auto& output, auto& validation)
            { return readPresentationEnum(value, field, output, validation, ScrollModeNames); });
        valid &= readProperty(object, path, "scrollSpeed", config.scrollSpeed,
                              result, readUnsigned<uint16_t>);
        valid &= readProperty(object, path, "scrollStartDelayMs", config.scrollStartDelayMs,
                              result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, "scrollEndDelayMs", config.scrollEndDelayMs,
                              result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, "scrollGapPixels", config.scrollGapPixels,
                              result, readUnsigned<uint16_t>);
        return valid;
    }

    template<uint8_t Version, typename... Properties>
    bool deserializeAppearance(
        JsonObjectConst object, const char* path, ViewAppearanceConfig& config,
        ValidationResult& result, Properties... viewProperties)
    {
        if (Version < 4)
        {
            const char* properties[] = {"color", viewProperties...};
            return validateProperties(object, path, properties, result) &&
                   readProperty(object, path, "color", config.foregroundColor, result, readColor);
        }

        const char* properties[] = {
            "foregroundColor", "foregroundBrightness",
            "backgroundColor", "backgroundBrightness", viewProperties...
        };
        const char* currentProperties[] = {
            "foregroundColor", "foregroundBrightness", "backgroundColor", "backgroundBrightness",
            "alignment", "overflow", "scrollMode", "scrollSpeed", "scrollStartDelayMs",
            "scrollEndDelayMs", "scrollGapPixels", viewProperties...
        };
        if (!(Version < 5 ? validateProperties(object, path, properties, result)
                          : validateProperties(object, path, currentProperties, result)))
            return false;

        bool valid = readProperty(object, path, "foregroundColor", config.foregroundColor,
                                  result, readColor);
        valid &= readProperty(object, path, "foregroundBrightness", config.foregroundBrightness,
                              result, readUnsigned<uint8_t>);
        valid &= readProperty(object, path, "backgroundColor", config.backgroundColor,
                              result, readColor);
        valid &= readProperty(object, path, "backgroundBrightness", config.backgroundBrightness,
                              result, readUnsigned<uint8_t>);
        if (Version >= 5)
            valid &= deserializePresentation(object, path, config.presentation, result);
        return valid;
    }

    bool readAppearance(JsonVariantConst value, const char* path,
                        ViewAppearanceConfig& config, ValidationResult& result)
    {
        JsonObjectConst fields;
        return readObject(value, path, fields, result) &&
               deserializeAppearance<5>(fields, path, config, result);
    }

    bool readPaint(JsonObjectConst object, const char* path, AppearancePaint& paint,
                   ValidationResult& result)
    {
        bool valid = readProperty(object, path, "color", paint.color, result, readColor);
        valid &= readProperty(object, path, "brightness", paint.brightness, result, readUnsigned<uint8_t>);
        return valid;
    }

    bool readSolid(JsonVariantConst value, const char* path, AppearancePaint& paint, ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* fields[] = {"color", "brightness"};
        return readObject(value, path, object, result) && validateProperties(object, path, fields, result) &&
               readPaint(object, path, paint, result);
    }

    bool readAnimation(JsonVariantConst value, const char* path,
                       BackgroundAnimationConfig& config, ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* fields[] = {"effect", "primaryColor", "secondaryColor", "brightness", "speed"};
        if (!readObject(value, path, object, result) || !validateProperties(object, path, fields, result))
            return false;
        bool valid = readProperty(object, path, "effect", config.effect, result,
            [](JsonVariantConst value, const char* field, BackgroundEffect& output, ValidationResult& errors)
            {
                if (!value.is<const char*>())
                {
                    errors.addError(ValidationErrorCode::InvalidType, field, "Expected a JSON string");
                    return false;
                }
                const auto* effect = EffectRegistry::find(value.as<const char*>());
                if (!effect || value.as<JsonString>().size() != std::strlen(effect->id))
                {
                    errors.addError(ValidationErrorCode::InvalidEnumValue, field, "Unsupported background effect");
                    return false;
                }
                output = static_cast<BackgroundEffect>(effect - EffectRegistry::Effects);
                return true;
            });
        valid &= readProperty(object, path, "primaryColor", config.primaryColor, result, readColor);
        valid &= readProperty(object, path, "secondaryColor", config.secondaryColor, result, readColor);
        valid &= readProperty(object, path, "brightness", config.brightness, result, readUnsigned<uint8_t>);
        valid &= readProperty(object, path, "speed", config.speed, result, readUnsigned<uint16_t>);
        return valid;
    }

    bool readAppearanceLayers(JsonObjectConst object, const char* path, const char* flag,
                              bool& foregroundFlag, bool& backgroundFlag, AppearancePaint& foreground,
                              AppearancePaint& solid, BackgroundType& type,
                              BackgroundAnimationConfig& animation, ValidationResult& result)
    {
        bool valid = readProperty(object, path, "foreground", foreground, result,
            [&](JsonVariantConst value, const char* field, AppearancePaint& paint, ValidationResult& errors)
            {
                JsonObjectConst layer;
                const char* fields[] = {flag, "color", "brightness"};
                if (!readObject(value, field, layer, errors) || !validateProperties(layer, field, fields, errors))
                    return false;
                const bool flagValid = readProperty(layer, field, flag, foregroundFlag, errors, readBoolean);
                return readPaint(layer, field, paint, errors) && flagValid;
            });
        valid &= readProperty(object, path, "background", solid, result,
            [&](JsonVariantConst value, const char* field, AppearancePaint& paint, ValidationResult& errors)
            {
                JsonObjectConst layer;
                const char* fields[] = {flag, "type", "solid", "animation"};
                if (!readObject(value, field, layer, errors) || !validateProperties(layer, field, fields, errors))
                    return false;
                bool validLayer = readProperty(layer, field, flag, backgroundFlag, errors, readBoolean);
                validLayer &= readProperty(layer, field, "type", type, errors,
                    [](auto v, auto p, auto& output, auto& validation)
                    { return readPresentationEnum(v, p, output, validation, BackgroundTypes); });
                validLayer &= readProperty(layer, field, "solid", paint, errors, readSolid);
                validLayer &= readProperty(layer, field, "animation", animation, errors, readAnimation);
                return validLayer;
            });
        return valid;
    }

    bool readGlobalAppearance(JsonVariantConst value, const char* path,
                              GlobalAppearanceConfig& config, ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* fields[] = {"foreground", "background"};
        return readObject(value, path, object, result) && validateProperties(object, path, fields, result) &&
            readAppearanceLayers(object, path, "enabled", config.foregroundEnabled, config.backgroundEnabled,
                config.foreground, config.solid, config.backgroundType, config.animation, result);
    }

    bool readNormalAppearance(JsonVariantConst value, const char* path,
                              NormalViewAppearanceConfig& config, ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* fields[] = {"foreground", "background", "alignment", "overflow",
            "scrollMode", "scrollSpeed", "scrollStartDelayMs", "scrollEndDelayMs", "scrollGapPixels"};
        if (!readObject(value, path, object, result) || !validateProperties(object, path, fields, result))
            return false;
        AppearancePaint foreground, solid;
        const bool layers = readAppearanceLayers(object, path, "global", config.globalForeground,
            config.globalBackground, foreground, solid, config.backgroundType, config.animation, result);
        config.foregroundColor = foreground.color;
        config.foregroundBrightness = foreground.brightness;
        config.backgroundColor = solid.color;
        config.backgroundBrightness = solid.brightness;
        return deserializePresentation(object, path, config.presentation, result) && layers;
    }

    template<uint8_t Version, typename Appearance, typename... Properties>
    bool deserializeComponentAppearance(JsonObjectConst object, const char* path, Appearance& config,
                                         ValidationResult& result, Properties... properties)
    {
        if constexpr (Version < 14)
            return deserializeAppearance<Version>(object, path, config, result, properties...);
        else
        {
            const char* fields[] = {"appearance", properties...};
            if (!validateProperties(object, path, fields, result))
                return false;
            if constexpr (Version >= 20)
                return readProperty(object, path, "appearance", config, result, readNormalAppearance);
            else
                return readProperty(object, path, "appearance", static_cast<ViewAppearanceConfig&>(config),
                                    result, readAppearance);
        }
    }

    template<uint8_t Version, typename... Properties>
    bool deserializeViewAppearance(JsonObjectConst object, const char* path, NormalViewAppearanceConfig& config,
                                   ViewMode& mode, ViewDurationConfig& duration, ValidationResult& result,
                                   Properties... properties)
    {
        if constexpr (Version < 8)
        {
            mode = ViewMode::Manual;
            return deserializeComponentAppearance<Version>(object, path, config, result, properties...);
        }
        else if constexpr (Version == 8)
        {
            bool enabled = false;
            const bool valid = deserializeComponentAppearance<Version>(object, path, config, result, properties..., "enabled") &&
                               readProperty(object, path, "enabled", enabled, result, readBoolean);
            mode = enabled ? ViewMode::Manual : ViewMode::Off;
            return valid;
        }
        else
        {
            if constexpr (Version >= 10)
            {
                if (!deserializeComponentAppearance<Version>(object, path, config, result, properties..., "mode",
                                                     "durationPolicy", "minimumDurationMs", "maximumDurationMs"))
                    return false;

                bool valid = readProperty(object, path, "durationPolicy", duration.policy, result,
                    [](auto value, auto field, auto& output, auto& validation)
                    { return readPresentationEnum(value, field, output, validation, ViewDurationNames); });
                valid &= readProperty(object, path, "minimumDurationMs", duration.minimumDurationMs,
                                      result, readUnsigned<uint32_t>);
                valid &= readProperty(object, path, "maximumDurationMs", duration.maximumDurationMs,
                                      result, readUnsigned<uint32_t>);
                if (!valid)
                    return false;
            }
            else if (!deserializeComponentAppearance<Version>(object, path, config, result, properties..., "mode"))
            {
                return false;
            }
            return readProperty(object, path, "mode", mode, result,
                [](auto value, auto field, auto& output, auto& validation)
                { return readPresentationEnum(value, field, output, validation, ViewModeNames); });
        }
    }

    // --------------------------------------------------
    // Time view deserialization
    // --------------------------------------------------

    template<uint8_t Version>
    bool deserializeTimeView(JsonVariantConst value, const char* path,
                             TimeViewConfig& config, bool& use24HourFormat, ValidationResult& result)
    {
        JsonObjectConst object;
        if (!readObject(value, path, object, result))
            return false;

        const auto appearance = [&](auto... properties)
        {
            return deserializeViewAppearance<Version>(object, path, config.appearance, config.mode,
                                                      config.duration, result, properties...);
        };
        if constexpr (Version < 17)
        {
            if (!appearance("use24HourFormat", "blinkColon") ||
                !readProperty(object, path, "use24HourFormat", use24HourFormat, result, readBoolean))
                return false;
        }
        else if (!appearance("blinkColon"))
            return false;
        return readProperty(object, path, "blinkColon", config.blinkColon, result, readBoolean);
    }

    template<uint8_t Version>
    bool deserializeDateView(JsonVariantConst value, const char* path,
                             DateViewConfig& config, DateFormat& format, ValidationResult& result)
    {
        JsonObjectConst object;
        if (!readObject(value, path, object, result))
            return false;

        const auto appearance = [&](auto... properties)
        {
            return deserializeViewAppearance<Version>(object, path, config.appearance, config.mode,
                                                      config.duration, result, properties...);
        };
        if constexpr (Version < 17)
            return appearance("format") && readProperty(object, path, "format", format, result, readDateFormat);
        else
            return appearance();
    }

    // --------------------------------------------------
    // Temperature view deserialization
    // --------------------------------------------------

    template<uint8_t Version>
    bool deserializeTemperatureView(
        JsonVariantConst value,
        const char* path,
        TemperatureViewConfig& config,
        ValidationResult& result)
    {
        JsonObjectConst object;

        if (!readObject(value, path, object, result))
        {
            return false;
        }

        const bool appearanceValid = Version >= 21
            ? deserializeViewAppearance<Version>(object, path, config.appearance, config.mode, config.duration,
                                                  result, "showIcon", "foregroundMode", "temperatureGradient")
            : Version < 16
            ? deserializeViewAppearance<Version>(object, path, config.appearance, config.mode, config.duration,
                                                  result, "unit", "showIcon")
            : deserializeViewAppearance<Version>(object, path, config.appearance, config.mode, config.duration,
                                                  result, "showIcon");
        if (!appearanceValid)
        {
            return false;
        }

        bool valid = true;

        if constexpr (Version < 16)
        {
            TemperatureUnit legacyUnit{};
            valid &= readProperty(object, path, "unit", legacyUnit, result, readTemperatureUnit);
        }

        valid &= readProperty(
            object, path, "showIcon",
            config.showIcon, result, readBoolean
        );

        if constexpr (Version >= 21)
        {
            auto mode = object["foregroundMode"];
            if (mode == "fixed" || mode == "temperature")
                config.foreground.temperatureDependent = mode == "temperature";
            else
            {
                result.addError(ValidationErrorCode::InvalidEnumValue, path, "Unsupported foreground mode");
                valid = false;
            }
            auto anchors = object["temperatureGradient"].template as<JsonArrayConst>();
            if (anchors.size() != TemperatureForeground::Count)
            {
                result.addError(ValidationErrorCode::InvalidArrayCount, path, "Expected five temperature anchors");
                return false;
            }
            constexpr const char* fields[] = {"thresholdCelsius", "color"};
            size_t i = 0;
            for (auto node : anchors)
            {
                char entryPath[ConfigurationLimits::MaxValidationPathLength + 1];
                std::snprintf(entryPath, sizeof(entryPath), "%s.temperatureGradient[%u]", path, static_cast<unsigned>(i));
                JsonObjectConst entry;
                auto& anchor = config.foreground.anchors[i++];
                if (!readObject(node, entryPath, entry, result) || !validateProperties(entry, entryPath, fields, result))
                    return false;
                float temperature = 0;
                if (!readProperty(entry, entryPath, "thresholdCelsius", temperature, result, readFloat))
                    return false;
                const float tenths = temperature * 10.0f;
                const float rounded = std::round(tenths);
                if (!std::isfinite(tenths) || rounded < TemperatureForeground::Minimum ||
                    rounded > TemperatureForeground::Maximum || std::fabs(tenths - rounded) > 0.0002f)
                {
                    result.addError(ValidationErrorCode::InvalidValue, entryPath,
                                    "Use -100 to 150 Celsius in tenths of a degree");
                    return false;
                }
                anchor.tenthsC = static_cast<int16_t>(rounded);
                valid &= readProperty(entry, entryPath, "color", anchor.color, result, readColor);
            }
        }

        return valid;
    }

    // --------------------------------------------------
    // Text view deserialization
    // --------------------------------------------------

    template<uint8_t Version>
    bool deserializeTextView(
        JsonVariantConst value,
        const char* path,
        TextViewConfig& config,
        ValidationResult& result)
    {
        JsonObjectConst object;

        if (!readObject(value, path, object, result))
        {
            return false;
        }

        const bool appearanceValid = Version < 5
            ? deserializeViewAppearance<Version>(object, path, config.appearance, config.mode, config.duration, result, "text", "pixelsPerSecond")
            : deserializeViewAppearance<Version>(object, path, config.appearance, config.mode, config.duration, result, "text");
        if (!appearanceValid)
        {
            return false;
        }

        bool valid = true;

        valid &= readProperty(
            object, path, "text",
            config.text, result,
            readString<sizeof(config.text)>
        );

        if (Version < 5)
        {
            auto& presentation = config.appearance.presentation;
            presentation.alignment = ContentAlignment::Left;
            presentation.overflow = ContentOverflow::Scroll;
            presentation.scrollMode = ScrollMode::Loop;
            presentation.scrollStartDelayMs = 0;
            presentation.scrollEndDelayMs = 0;
            presentation.scrollGapPixels = BoardConfig::MATRIX_WIDTH;
            valid &= readProperty(object, path, "pixelsPerSecond", presentation.scrollSpeed,
                                  result, readUnsigned<uint16_t>);
        }

        return valid;
    }

    // --------------------------------------------------
    // Views configuration deserialization
    // --------------------------------------------------

    template<uint8_t Version>
    bool deserializeViews(
        JsonVariantConst value,
        const char* path,
        DisplayConfig& display,
        ValidationResult& result)
    {
        auto& config = display.views;
        JsonObjectConst object;

        if (!readObject(value, path, object, result))
        {
            return false;
        }

        static constexpr const char* properties[] =
        {
            "time",
            "date",
            "indoor",
            "outdoor",
            Version < 19 ? "scrolling" : "text"
        };

        constexpr const char* weatherProperties[] = {"time", "date", "indoor", "outdoor", "text", "humidity", "pressure"};
        constexpr const char* copyrightProperties[] = {
            "time", "date", "indoor", "outdoor", "text", "humidity", "pressure", "copyright"
        };
        if (!(Version >= 23 ? validateProperties(object, path, copyrightProperties, result)
              : Version >= 22 ? validateProperties(object, path, weatherProperties, result)
                              : validateProperties(object, path, properties, result)))
            return false;

        bool valid = true;
        if constexpr (Version >= 22)
        {
            const auto weather = [](JsonVariantConst input, const char* field, WeatherViewConfig& view,
                                    ValidationResult& validation)
            {
                JsonObjectConst source;
                return readObject(input, field, source, validation) &&
                    deserializeViewAppearance<Version>(source, field, view.appearance, view.mode, view.duration, validation);
            };
            valid &= readProperty(object, path, "humidity", config.humidity, result, weather);
            valid &= readProperty(object, path, "pressure", config.pressure, result, weather);
        }

        valid &= readProperty(
            object, path, "time",
            config.time, result,
            [&](auto input, auto field, auto& output, auto& validation)
            { return deserializeTimeView<Version>(input, field, output, display.use24HourFormat, validation); }
        );

        valid &= readProperty(
            object, path, "date",
            config.date, result,
            [&](auto input, auto field, auto& output, auto& validation)
            { return deserializeDateView<Version>(input, field, output, display.dateFormat, validation); }
        );

        if constexpr (Version < 21)
        {
            config.indoor.foreground = {};
            config.outdoor.foreground = TemperatureForeground::outdoor();
        }
        valid &= readProperty(
            object, path, "indoor",
            config.indoor, result,
            deserializeTemperatureView<Version>
        );

        valid &= readProperty(
            object, path, "outdoor",
            config.outdoor, result,
            deserializeTemperatureView<Version>
        );

        valid &= readProperty(
            object, path, properties[4],
            config.text, result,
            deserializeTextView<Version>
        );

        if constexpr (Version >= 23)
        {
            valid &= readProperty(object, path, "copyright", config.copyright, result,
                [](JsonVariantConst input, const char* field, CopyrightViewConfig& view,
                   ValidationResult& validation)
                {
                    JsonObjectConst source;
                    if (!readObject(input, field, source, validation))
                        return false;

                    if constexpr (Version >= 24)
                    {
                        return deserializeViewAppearance<Version>(source, field, view.appearance,
                                   view.mode, view.duration, validation, "text") &&
                            readProperty(source, field, "text", view.text, validation,
                                         readString<sizeof(view.text)>);
                    }
                    else
                    {
                        view.resetText();
                        return deserializeViewAppearance<Version>(source, field, view.appearance,
                                                                  view.mode, view.duration, validation);
                    }
                });
        }

        return valid;
    }

    // --------------------------------------------------
    // Display configuration deserialization
    // --------------------------------------------------

    template<uint8_t Version>
    bool deserializeBrightnessOverlay(JsonVariantConst value, const char* path,
                                      BrightnessOverlayConfig& config, ValidationResult& result)
    {
        JsonObjectConst object;
        if (!readObject(value, path, object, result) ||
            !deserializeComponentAppearance<Version>(object, path, config.appearance, result, "durationMs"))
            return false;

        return readProperty(object, path, "durationMs", config.durationMs, result, readUnsigned<uint32_t>);
    }

    bool deserializeSettingsMenu(JsonVariantConst value, const char* path,
                                 SettingsMenuConfig& config, ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* properties[] = {"inactivityTimeoutMs", "appearance"};
        if (!readObject(value, path, object, result))
            return false;

        constexpr const char* editingProperties[] = {
            "inactivityTimeoutMs", "appearance", "editingForegroundColor"
        };
        const bool hasEditingColor = !object["editingForegroundColor"].isUnbound();
        if (!(hasEditingColor ? validateProperties(object, path, editingProperties, result)
                              : validateProperties(object, path, properties, result)))
            return false;

        bool valid = readProperty(object, path, "inactivityTimeoutMs", config.inactivityTimeoutMs,
                                  result, readUnsigned<uint32_t>);
        valid &= readProperty(object, path, "appearance", config.appearance, result, readAppearance);
        if (hasEditingColor)
            valid &= readProperty(object, path, "editingForegroundColor", config.editingForegroundColor,
                                  result, readColor);
        return valid;
    }

    bool deserializeOverlays(JsonVariantConst value, const char* path,
                             DisplayOverlaysConfig& config, ValidationResult& result)
    {
        JsonObjectConst object;
        constexpr const char* fields[] = {"brightness", "settings"};
        if (!readObject(value, path, object, result) || !validateProperties(object, path, fields, result))
            return false;
        bool valid = readProperty(object, path, "brightness", config.brightness,
                                  result, deserializeBrightnessOverlay<14>);
        valid &= readProperty(object, path, "settings", config.settings, result, deserializeSettingsMenu);
        return valid;
    }

    bool deserializeDisplay(
        JsonVariantConst value,
        const char* path,
        DisplayConfig& config,
        ValidationResult& result,
        uint16_t schemaVersion)
    {
        JsonObjectConst object;

        if (!readObject(value, path, object, result))
        {
            return false;
        }

        static constexpr const char* properties[] =
        {
            "brightness",
            "presence",
            "sequence",
            "views"
        };

        constexpr const char* currentProperties[] =
        {
            "brightness", "presence", "sequence", "views", "manualViewTimeoutMs"
        };

        constexpr const char* overlayProperties[] = {
            "brightness", "presence", "sequence", "views", "manualViewTimeoutMs", "brightnessOverlay"
        };
        constexpr const char* menuProperties[] = {
            "brightness", "presence", "sequence", "views", "manualViewTimeoutMs", "brightnessOverlay",
            "settingsMenu"
        };
        constexpr const char* sensorProperties[] = {
            "brightness", "sequence", "views", "manualViewTimeoutMs", "brightnessOverlay", "settingsMenu"
        };
        constexpr const char* consolidatedProperties[] = {
            "brightness", "sequence", "views", "manualViewTimeoutMs", "overlays"
        };
        constexpr const char* globalUnitProperties[] = {
            "brightness", "sequence", "views", "manualViewTimeoutMs", "overlays", "temperatureUnit"
        };
        constexpr const char* regionalProperties[] = {
            "brightness", "sequence", "views", "manualViewTimeoutMs", "overlays", "temperatureUnit",
            "use24HourFormat", "dateFormat"
        };
        constexpr const char* appearanceProperties[] = {
            "brightness", "sequence", "views", "manualViewTimeoutMs", "overlays", "temperatureUnit",
            "use24HourFormat", "dateFormat", "appearance"
        };
        constexpr const char* weatherProperties[] = {
            "brightness", "sequence", "views", "manualViewTimeoutMs", "overlays", "temperatureUnit",
            "use24HourFormat", "dateFormat", "appearance", "pressureUnit"
        };
        const bool legacyTimeout = schemaVersion < 3;
        const bool legacyMenu = schemaVersion < 7;
        const bool legacyBrightness = schemaVersion < 6;
        if (!(legacyTimeout ? validateProperties(object, path, properties, result)
              : legacyBrightness ? validateProperties(object, path, currentProperties, result)
              : legacyMenu ? validateProperties(object, path, overlayProperties, result)
              : schemaVersion < 13 ? validateProperties(object, path, menuProperties, result)
              : schemaVersion < 14 ? validateProperties(object, path, sensorProperties, result)
              : schemaVersion < 16 ? validateProperties(object, path, consolidatedProperties, result)
              : schemaVersion < 17 ? validateProperties(object, path, globalUnitProperties, result)
              : schemaVersion < 20 ? validateProperties(object, path, regionalProperties, result)
              : schemaVersion < 22 ? validateProperties(object, path, appearanceProperties, result)
              : validateProperties(object, path, weatherProperties, result)))
        {
            return false;
        }

        bool valid = true;

        if (!legacyTimeout)
        {
            valid &= readProperty(
                object, path, "manualViewTimeoutMs",
                config.manualViewTimeoutMs, result, readUnsigned<uint32_t>
            );
        }

        valid &= readProperty(
            object, path, "brightness",
            config.brightness, result,
            legacyBrightness ? deserializeBrightness<0> :
            schemaVersion < 12 ? deserializeBrightness<1> :
            schemaVersion < 25 ? deserializeBrightness<2> : deserializeBrightness<3>
        );

        if (schemaVersion >= 20)
            valid &= readProperty(object, path, "appearance", config.appearance, result, readGlobalAppearance);

        if (schemaVersion >= 14)
            valid &= readProperty(object, path, "overlays", config.overlays, result, deserializeOverlays);
        else
        {
            if (!legacyBrightness)
                valid &= readProperty(object, path, "brightnessOverlay", config.overlays.brightness,
                                      result, deserializeBrightnessOverlay<5>);
            if (!legacyMenu)
                valid &= readProperty(object, path, "settingsMenu", config.overlays.settings,
                                      result, deserializeSettingsMenu);
        }

        if (schemaVersion < 13)
        {
            DisplayPresenceConfig legacyPresence;
            valid &= readProperty(object, path, "presence", legacyPresence, result, deserializeDisplayPresence);
        }

        valid &= readProperty(
            object, path, "sequence",
            config.sequence, result,
            schemaVersion < 9 ? deserializeSequence<true> :
            schemaVersion < 22 ? deserializeSequence<false> :
            deserializeSequence<false, ConfigurationLimits::MaxDisplaySequenceEntries>
        );

        valid &= readProperty(
            object, path, "views",
            config, result,
            schemaVersion < 4 ? deserializeViews<3> :
            schemaVersion < 5 ? deserializeViews<4> :
            schemaVersion < 8 ? deserializeViews<5> :
            schemaVersion == 8 ? deserializeViews<8> :
            schemaVersion == 9 ? deserializeViews<9> :
            schemaVersion < 14 ? deserializeViews<10> :
            schemaVersion < 16 ? deserializeViews<14> :
            schemaVersion < 17 ? deserializeViews<16> :
            schemaVersion < 19 ? deserializeViews<17> :
            schemaVersion < 20 ? deserializeViews<19> :
            schemaVersion < 21 ? deserializeViews<20> :
            schemaVersion < 22 ? deserializeViews<21> :
            schemaVersion < 23 ? deserializeViews<22> :
            schemaVersion < 24 ? deserializeViews<23> : deserializeViews<24>
        );

        if (schemaVersion >= 17)
        {
            valid &= readProperty(object, path, "use24HourFormat", config.use24HourFormat, result, readBoolean);
            valid &= readProperty(object, path, "dateFormat", config.dateFormat, result, readDateFormat);
        }

        if (schemaVersion >= 16)
            valid &= readProperty(object, path, "temperatureUnit", config.temperatureUnit, result, readTemperatureUnit);
        else if (valid)
            valid &= readTemperatureUnit(object["views"]["indoor"]["unit"], "display.views.indoor.unit",
                                         config.temperatureUnit, result);

        if (schemaVersion >= 22)
            valid &= readProperty(object, path, "pressureUnit", config.pressureUnit, result, readPressureUnit);

        if (valid && schemaVersion < 19)
        {
            for (size_t i = 0; i < config.sequence.entryCount; ++i)
            {
                auto& entry = config.sequence.entries[i];
                if (std::strcmp(entry.id, "scrolling") == 0)
                    std::strcpy(entry.id, "text");
            }
        }

        if (valid && schemaVersion < 9)
        {
            auto modes = config.views.modes();
            const auto sequence = object["sequence"].as<JsonArrayConst>();
            const auto copyrightView = normalViewIndex("copyright");
            for (size_t i = 0; i < config.sequence.entryCount; ++i)
            {
                const auto& entry = config.sequence.entries[i];
                const auto view = normalViewIndex(entry.id);
                if (view < NormalViewCount && view != copyrightView && modes[view] != ViewMode::Off &&
                    sequence[i]["enabled"].as<bool>() && entry.durationMs > 0)
                    modes[view] = ViewMode::Auto;
            }
            config.views.setModes(modes);
        }

        if (valid && schemaVersion < 22)
        {
            auto& sequence = config.sequence;
            size_t insertionIndex = sequence.entryCount;
            for (size_t i = 0; i < sequence.entryCount; ++i)
            {
                if (std::strcmp(sequence.entries[i].id, "outdoor") == 0)
                {
                    insertionIndex = i + 1;
                    break;
                }
            }

            // Shift the suffix into the two slots reserved for migration.
            for (size_t i = sequence.entryCount; i > insertionIndex; --i)
                sequence.entries[i + 1] = sequence.entries[i - 1];

            sequence.entries[insertionIndex] = {"humidity", 0};
            sequence.entries[insertionIndex + 1] = {"pressure", 0};
            sequence.entryCount += 2;
        }
        return valid;
    }

    // --------------------------------------------------
    // Application configuration deserialization
    // --------------------------------------------------

    bool deserializeApplication(
        JsonVariantConst value,
        ApplicationConfig& config,
        ValidationResult& result)
    {
        JsonObjectConst object;

        if (!readObject(value, "", object, result))
        {
            return false;
        }

        // Check schema version before interpreting
        // any version-specific properties.

        if (object["schemaVersion"].isUnbound())
        {
            result.addError(
                ValidationErrorCode::MissingProperty,
                "schemaVersion",
                "Required JSON property is missing"
            );

            return false;
        }

        // Read the version into a wider integer so that
        // unsupported versions are detected before narrowing.

        uint64_t schemaVersion = 0;

        if (!readUnsigned(
                object["schemaVersion"],
                "schemaVersion",
                schemaVersion,
                result))
        {
            return false;
        }

        if (schemaVersion < 1 || schemaVersion > ConfigurationLimits::SchemaVersion)
        {
            result.addError(
                ValidationErrorCode::UnsupportedSchemaVersion,
                "schemaVersion",
                "Unsupported configuration schema version"
            );

            return false;
        }

        config.schemaVersion =
            static_cast<uint16_t>(schemaVersion);

        constexpr const char* legacyProperties[] = {"schemaVersion", "device", "services", "display"};
        constexpr const char* properties[] = {"schemaVersion", "device", "services", "sensors", "display"};
        constexpr const char* auxProperties[] = {"schemaVersion", "device", "services", "sensors", "display", "aux"};
        if (!(schemaVersion < 11 ? validateProperties(object, "", legacyProperties, result)
              : schemaVersion < 23 ? validateProperties(object, "", properties, result)
                                   : validateProperties(object, "", auxProperties, result)))
            return false;

        if (schemaVersion < 23)
        {
            config.aux = AuxButtonConfig{};
            config.display.views.copyright = CopyrightViewConfig{};
        }

        bool valid = true;

        valid &= deserializeDevice(object["device"], "device", config.device, result, schemaVersion);
        valid &= deserializeServices(object["services"], "services", config.services, result,
                                     static_cast<uint16_t>(schemaVersion), config.sensors);
        if (schemaVersion >= 11)
            valid &= readProperty(object, "", "sensors", config.sensors, result,
                                  schemaVersion < 13 ? deserializeSensors<11> :
                                  schemaVersion < 15 ? deserializeSensors<13> : deserializeSensors<15>);

        if (schemaVersion >= 23)
            valid &= readProperty(object, "", "aux", config.aux, result, deserializeAux);

        valid &= readProperty(
            object, "", "display",
            config.display, result,
            [schemaVersion](JsonVariantConst value, const char* path,
                            DisplayConfig& display, ValidationResult& validation)
            {
                return deserializeDisplay(value, path, display, validation,
                                          static_cast<uint16_t>(schemaVersion));
            }
        );

        return valid;
    }

    class MemoryReader final
    {
    public:
        MemoryReader(
            const uint8_t* data,
            size_t size)
            : _data(data),
            _size(size)
        {
        }

        int read()
        {
            if (_position >= _size)
            {
                return -1;
            }

            return _data[_position++];
        }

        size_t readBytes(
            char* buffer,
            size_t length)
        {
            const size_t remaining =
                _size - _position;

            const size_t count =
                length < remaining
                    ? length
                    : remaining;

            if (count > 0)
            {
                memcpy(
                    buffer,
                    _data + _position,
                    count
                );

                _position += count;
            }

            return count;
        }

        size_t available() const
        {
            return _size - _position;
        }

    private:
        const uint8_t* _data;
        size_t _size;
        size_t _position = 0;
    };

    template<typename TInput>
    bool parseConfiguration(TInput& input, JsonDocument& document, ValidationResult& result)
    {
        result.clear();

        // Parse the JSON document with bounded nesting.

        const DeserializationError error =
            deserializeJson(
                document,
                input,
                DeserializationOption::NestingLimit(10)
            );

        if (error)
        {
            ValidationErrorCode code =
                ValidationErrorCode::InvalidJson;

            if (error == DeserializationError::NoMemory)
            {
                code =
                    ValidationErrorCode::OutOfMemory;
            }
            else if (error == DeserializationError::TooDeep)
            {
                code =
                    ValidationErrorCode::JsonNestingLimitExceeded;
            }

            result.addError(
                code,
                "",
                error.c_str()
            );

            return false;
        }

        if (document.overflowed())
        {
            result.addError(
                ValidationErrorCode::OutOfMemory,
                "",
                "JSON document allocation failed"
            );

            return false;
        }

        // Reject unexpected trailing content.
        // Only JSON whitespace is allowed.

        while (input.available() > 0)
        {
            const int character = input.read();

            if (character != ' '  &&
                character != '\t' &&
                character != '\r' &&
                character != '\n')
            {
                result.addError(
                    ValidationErrorCode::InvalidJson,
                    "",
                    "Unexpected content after JSON document"
                );

                return false;
            }
        }

        return true;
    }

    bool decodeConfiguration(JsonVariantConst document, ApplicationConfig& scratch,
                             ValidationResult& result, bool* migrated, uint16_t* sourceVersion)
    {
        if (!deserializeApplication(
                document,
                scratch,
                result))
        {
            return false;
        }

        if (!result.isValid())
        {
            return false;
        }

        const auto version = scratch.schemaVersion;
        const bool legacy = version < ConfigurationLimits::SchemaVersion;
        if (legacy)
        {
            // The decoded fields are preserved and new fields already hold
            // their migration defaults.
            scratch.schemaVersion = ConfigurationLimits::SchemaVersion;
            if (!ConfigurationValidator::validate(scratch, result))
                return false;
        }
        if (migrated)
            *migrated = legacy;

        if (sourceVersion)
            *sourceVersion = version;

        return true;
    }

    template<typename TInput>
    bool deserializeConfiguration(
        TInput& input, ApplicationConfig& config, ValidationResult& result,
        bool* migrated = nullptr, uint16_t* sourceVersion = nullptr)
    {
        ConfigurationHeapAllocator allocator("load JSON");
        JsonDocument document(&allocator);
        if (!parseConfiguration(input, document, result))
            return false;

        // Decode into a temporary configuration.
        // The caller's configuration remains unchanged
        // if any deserialization error occurs.

        std::unique_ptr<ApplicationConfig> candidate(
            new (std::nothrow) ApplicationConfig{}
        );

        if (!candidate)
        {
            logConfigurationAllocationFailure("decode candidate", sizeof(ApplicationConfig));
            result.addError(
                ValidationErrorCode::OutOfMemory,
                "",
                "Unable to allocate configuration candidate"
            );

            return false;
        }

        if (!decodeConfiguration(document.as<JsonVariantConst>(), *candidate, result, migrated, sourceVersion))
            return false;

        config = *candidate;
        return true;
    }

} // namespace

// --------------------------------------------------
// Public serialization interface
// --------------------------------------------------

bool ConfigurationSerializer::decodeDocument(
    JsonVariantConst document, ApplicationConfig& scratch, ValidationResult& result)
{
    result.clear();
    return deserializeApplication(document, scratch, result) && result.isValid();
}

bool ConfigurationSerializer::deserializeScratch(
    Stream& input, ApplicationConfig& scratch, ValidationResult& result,
    bool* migrated, uint16_t* sourceVersion)
{
    ConfigurationHeapAllocator allocator("load JSON");
    JsonDocument document(&allocator);
    STARTUP_HEAP_ONCE("configuration.parse.before");
    const bool parsed = parseConfiguration(input, document, result);
    STARTUP_HEAP_ONCE("configuration.parse.after");
    if (!parsed)
        return false;
#if defined(WOKWI_SIMULATION) && defined(MATRIX_CLOCK_ENABLE_HTTP)
    static bool reported = false; // Configuration owner only.
    logConfigurationHeapSample("storage JSON parsed, scratch allocated", sizeof(scratch), reported);
#endif
    return decodeConfiguration(document.as<JsonVariantConst>(), scratch, result, migrated, sourceVersion);
}

bool ConfigurationSerializer::buildDocument(
    const ApplicationConfig& config,
    JsonDocument& document)
{
    // The writer supports the schema 22 and 23 field layouts.
    if (config.schemaVersion < 22 || config.schemaVersion > ConfigurationLimits::SchemaVersion)
        return false;

    // Prevent access outside fixed-size arrays.

    if (config.display.brightness.curvePointCount >
            ConfigurationLimits::MaxBrightnessCurvePoints ||
        config.display.sequence.entryCount >
            ConfigurationLimits::MaxDisplaySequenceEntries)
    {
        return false;
    }

    JsonObject root = document.to<JsonObject>();

    root["schemaVersion"] = config.schemaVersion;

    serializeDevice(
        root["device"].to<JsonObject>(),
        config.device
    );

    serializeServices(
        root["services"].to<JsonObject>(),
        config.services
    );

    serializeAmbientLight(root["sensors"].to<JsonObject>()["ambientLight"].to<JsonObject>(),
                          config.sensors.ambientLight);
    serializePresence(root["sensors"]["presence"].to<JsonObject>(), config.sensors.presence);
    serializeTemperatureSensor(root["sensors"]["temperature"].to<JsonObject>(), config.sensors.temperature);
    serializeDisplay(
        root["display"].to<JsonObject>(),
        config.display,
        config.schemaVersion
    );

    if (config.schemaVersion >= 23)
        serializeAux(root["aux"].to<JsonObject>(), config.aux);

    return !document.overflowed();
}

bool ConfigurationSerializer::serialize(
    const ApplicationConfig& config,
    Print& output,
    bool pretty)
{
    JsonDocument document;
    if (!buildDocument(config, document))
        return false;

    // Verify that the complete document was written.

    const size_t expectedBytes = pretty
        ? measureJsonPretty(document)
        : measureJson(document);

    const size_t writtenBytes = pretty
        ? serializeJsonPretty(document, output)
        : serializeJson(document, output);

    return writtenBytes == expectedBytes;
}


bool ConfigurationSerializer::deserialize(
    Stream& input,
    ApplicationConfig& config,
    ValidationResult& result)
{
    return deserializeConfiguration(
        input,
        config,
        result
    );
}


bool ConfigurationSerializer::deserialize(
    const uint8_t* input,
    size_t inputSize,
    ApplicationConfig& config,
    ValidationResult& result,
    bool* migrated, uint16_t* sourceVersion)
{
    result.clear();

    if (input == nullptr || inputSize == 0)
    {
        result.addError(
            ValidationErrorCode::InvalidJson,
            "",
            "Empty or invalid JSON input buffer"
        );

        return false;
    }

    MemoryReader reader(
        input,
        inputSize
    );

    return deserializeConfiguration(
        reader,
        config,
        result,
        migrated, sourceVersion
    );
}
