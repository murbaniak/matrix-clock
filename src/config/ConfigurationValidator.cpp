#include "../display/effects/EffectRegistry.h"
#include <cstring>
#include <cstdio>
#include <cmath>

#include "ConfigurationValidator.h"
#include "../display/ViewRegistry.h"

namespace
{
    constexpr struct
    {
        AuxActionAssignment AuxButtonConfig::* assignment;
        const char* actionPath;
        const char* viewIdPath;
    } AuxGestures[] = {
        {&AuxButtonConfig::shortPress, "aux.shortPress.action", "aux.shortPress.viewId"},
        {&AuxButtonConfig::longPress, "aux.longPress.action", "aux.longPress.viewId"},
        {&AuxButtonConfig::doublePress, "aux.doublePress.action", "aux.doublePress.viewId"}
    };
}

bool validCoordinates(double latitude, double longitude)
{
    return std::isfinite(latitude) && latitude >= -90 && latitude <= 90 &&
           std::isfinite(longitude) && longitude >= -180 && longitude <= 180;
}

bool validLocationName(const char* text)
{
    const auto* bytes = reinterpret_cast<const unsigned char*>(text);
    while (*bytes)
    {
        const unsigned char first = *bytes++;
        if (first < 0x80)
        {
            if (first < 0x20 || first == 0x7f)
                return false;
            continue;
        }

        unsigned count;
        uint32_t code;
        if (first >= 0xc2 && first <= 0xdf)
        {
            count = 1;
            code = first & 0x1f;
        }
        else if (first >= 0xe0 && first <= 0xef)
        {
            count = 2;
            code = first & 0x0f;
        }
        else if (first >= 0xf0 && first <= 0xf4)
        {
            count = 3;
            code = first & 0x07;
        }
        else
        {
            return false;
        }

        const uint32_t minimum = count == 1 ? 0x80 : count == 2 ? 0x800 : 0x10000;
        while (count--)
        {
            if ((*bytes & 0xc0) != 0x80)
                return false;
            code = (code << 6) | (*bytes++ & 0x3f);
        }
        if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
            return false;
    }
    return true;
}

bool ConfigurationValidator::validate(
    const ApplicationConfig& config,
    ValidationResult& result
)
{
    result.clear();

    validateSchemaVersion(config, result);

    validateDevice(config.device, result);

    validateServices(config.services, result);
    validateAmbientLight(config.sensors.ambientLight, result);
    const auto& temperature = config.sensors.temperature;
    if (temperature.sampleIntervalMs < TemperatureSensorConfig::ConversionTimeMs)
        result.addError(ValidationErrorCode::ValueOutOfRange, "sensors.temperature.sampleIntervalMs",
                        "Temperature sample interval must allow a complete conversion");
    validatePositive(temperature.retryIntervalMs, "sensors.temperature.retryIntervalMs", result);
    validatePositive(temperature.failureThreshold, "sensors.temperature.failureThreshold", result);
    if (temperature.staleTimeoutMs <= temperature.sampleIntervalMs)
        result.addError(ValidationErrorCode::ConflictingValues, "sensors.temperature.staleTimeoutMs",
                        "Temperature stale timeout must exceed the sample interval");
    validatePresence(config.sensors.presence, result);

    if (config.display.pressureUnit != PressureUnit::HPa && config.display.pressureUnit != PressureUnit::InHg)
        result.addError(ValidationErrorCode::InvalidEnumValue, "display.pressureUnit", "Expected hPa or inHg");
    if (config.display.temperatureUnit != TemperatureUnit::Celsius &&
        config.display.temperatureUnit != TemperatureUnit::Fahrenheit)
        result.addError(ValidationErrorCode::InvalidEnumValue, "display.temperatureUnit",
                        "Unsupported temperature unit");
    validateDisplay(config.display, result);

    for (const auto& gesture : AuxGestures)
    {
        const auto& assignment = config.aux.*gesture.assignment;
        // AuxAction defines a contiguous range from None through Restart.
        if (assignment.action > AuxAction::Restart)
        {
            result.addError(ValidationErrorCode::InvalidEnumValue, gesture.actionPath, "Unsupported AUX action");
            continue;
        }

        const bool selectsView = assignment.action == AuxAction::SelectView;
        if (!validateString(assignment.viewId, sizeof(assignment.viewId), selectsView,
                            gesture.viewIdPath, result))
            continue;

        if (selectsView && normalViewIndex(assignment.viewId) == NormalViewCount)
            result.addError(ValidationErrorCode::UnknownReference, gesture.viewIdPath,
                            "Expected a normal view ID");
        if (!selectsView && assignment.viewId[0] != '\0')
            result.addError(ValidationErrorCode::ConflictingValues, gesture.viewIdPath,
                            "View ID must be empty for this AUX action");
    }

    return result.isValid();
}

bool ConfigurationValidator::validate(
    const ApplicationConfig& config,
    const ViewRegistry& viewRegistry,
    ValidationResult& result
)
{
    // Perform structural validation first.

    validate(config, result);

    // Append reference validation errors.

    validateViewReferences(
        config.display.sequence,
        viewRegistry,
        result
    );

    for (const auto& gesture : AuxGestures)
    {
        const auto& assignment = config.aux.*gesture.assignment;
        if (assignment.action == AuxAction::SelectView &&
            std::memchr(assignment.viewId, '\0', sizeof(assignment.viewId)) != nullptr &&
            normalViewIndex(assignment.viewId) < NormalViewCount &&
            viewRegistry.findView(assignment.viewId) == nullptr)
        {
            result.addError(ValidationErrorCode::UnknownReference, gesture.viewIdPath,
                            "AUX target view is not registered");
        }
    }

    const auto modes = config.display.views.modes();
    bool available = false;
    for (size_t i = 0; i < NormalViewCount; ++i)
        available |= modes[i] != ViewMode::Off && viewRegistry.findView(NormalViewIds[i]);
    if (!available)
        result.addError(ValidationErrorCode::UnknownReference, "display.views",
                        "At least one available normal view must be registered");

    return result.isValid();
}

void ConfigurationValidator::validateSchemaVersion(
    const ApplicationConfig& config,
    ValidationResult& result
)
{
    if (config.schemaVersion !=
        ConfigurationLimits::SchemaVersion)
    {
        result.addError(
            ValidationErrorCode::UnsupportedSchemaVersion,
            "schemaVersion",
            "Unsupported configuration schema version"
        );
    }
}

bool ConfigurationValidator::validateString(
    const char* value,
    size_t capacity,
    bool required,
    const char* path,
    ValidationResult& result
)
{
    if (value == nullptr ||
        capacity == 0 ||
        std::memchr(value, '\0', capacity) == nullptr)
    {
        result.addError(
            ValidationErrorCode::InvalidString,
            path,
            "String must be null-terminated"
        );

        return false;
    }

    if (required && value[0] == '\0')
    {
        result.addError(
            ValidationErrorCode::RequiredValueMissing,
            path,
            "Value must not be empty"
        );

        return false;
    }

    return true;
}

void ConfigurationValidator::validatePositive(
    uint32_t value,
    const char* path,
    ValidationResult& result
)
{
    if (value == 0)
    {
        result.addError(
            ValidationErrorCode::ValueOutOfRange,
            path,
            "Value must be greater than zero"
        );
    }
}

void ConfigurationValidator::validateDevice(
    const DeviceConfig& config,
    ValidationResult& result
)
{
    validateString(
        config.name,
        sizeof(config.name),
        true,
        "device.name",
        result
    );

    const auto& location = config.location;
    if (validateString(location.countryCode, sizeof(location.countryCode),
                       !location.resolved, "device.location.countryCode", result) &&
        location.countryCode[0])
    {
        // ISO 3166-1 alpha-2 assignments, excluding reserved codes.
        constexpr char countries[] =
            "AD AE AF AG AI AL AM AO AQ AR AS AT AU AW AX AZ BA BB BD BE BF BG BH BI BJ BL BM BN BO BQ BR BS BT BV BW BY BZ "
            "CA CC CD CF CG CH CI CK CL CM CN CO CR CU CV CW CX CY CZ DE DJ DK DM DO DZ EC EE EG EH ER ES ET FI FJ FK FM FO FR "
            "GA GB GD GE GF GG GH GI GL GM GN GP GQ GR GS GT GU GW GY HK HM HN HR HT HU ID IE IL IM IN IO IQ IR IS IT JE JM JO JP "
            "KE KG KH KI KM KN KP KR KW KY KZ LA LB LC LI LK LR LS LT LU LV LY MA MC MD ME MF MG MH MK ML MM MN MO MP MQ MR MS MT "
            "MU MV MW MX MY MZ NA NC NE NF NG NI NL NO NP NR NU NZ OM PA PE PF PG PH PK PL PM PN PR PS PT PW PY QA RE RO RS RU RW "
            "SA SB SC SD SE SG SH SI SJ SK SL SM SN SO SR SS ST SV SX SY SZ TC TD TF TG TH TJ TK TL TM TN TO TR TT TV TW TZ "
            "UA UG UM US UY UZ VA VC VE VG VI VN VU WF WS YE YT ZA ZM ZW";
        bool assigned = false;
        if (std::strlen(location.countryCode) == 2)
        {
            for (size_t i = 0; i + 1 < sizeof(countries); i += 3)
                assigned |= countries[i] == location.countryCode[0] &&
                            countries[i + 1] == location.countryCode[1];
        }
        if (!assigned)
            result.addError(ValidationErrorCode::InvalidString, "device.location.countryCode",
                            "Expected an assigned uppercase ISO 3166-1 alpha-2 code");
    }

    if (validateString(location.searchTerm, sizeof(location.searchTerm),
                       !location.resolved, "device.location.searchTerm", result) &&
        location.searchTerm[0])
    {
        if (!validLocationName(location.searchTerm) ||
            location.searchTerm[std::strspn(location.searchTerm, " ")] == '\0')
            result.addError(ValidationErrorCode::InvalidString, "device.location.searchTerm",
                            "Expected a nonblank city name or postal code in valid UTF-8");
    }

    if (validateString(location.name, sizeof(location.name), false, "device.location.name", result) &&
        (!validLocationName(location.name) || (!location.resolved && location.name[0])))
    {
        result.addError(ValidationErrorCode::InvalidString, "device.location.name",
                        "Expected valid UTF-8 and an empty name when unresolved");
    }

    if (location.resolved && !validCoordinates(location.latitude, location.longitude))
        result.addError(ValidationErrorCode::ValueOutOfRange, "device.location",
                        "Latitude or longitude is not finite or outside geographical limits");

}

void ConfigurationValidator::validateServices(
    const ServicesConfig& config,
    ValidationResult& result
)
{
    validateWiFi(config.wifi, result);

    validateDateTime(config.dateTime, result);



    const auto& weather = config.weather;
    if (weather.provider != WeatherProviderType::OpenMeteo)
        result.addError(ValidationErrorCode::InvalidEnumValue, "services.weather.provider",
                        "Unknown weather provider");

    if (weather.updateIntervalMs < 300000 || weather.updateIntervalMs > 86400000 ||
        weather.retryIntervalMs < 30000 || weather.retryIntervalMs > weather.updateIntervalMs ||
        weather.requestTimeoutMs < 1000 || weather.requestTimeoutMs > 30000 ||
        weather.staleTimeoutMs <= weather.updateIntervalMs || weather.staleTimeoutMs > 172800000)
    {
        result.addError(ValidationErrorCode::ValueOutOfRange, "services.weather",
                        "Invalid update, retry, request or stale interval");
    }

}

void ConfigurationValidator::validateWiFi(
    const WiFiConfig& config,
    ValidationResult& result
)
{
    validatePositive(
        config.connectionTimeoutMs,
        "services.wifi.connectionTimeoutMs",
        result
    );

    validatePositive(
        config.reconnectDelayMs,
        "services.wifi.reconnectDelayMs",
        result
    );

    validatePositive(
        config.pollIntervalMs,
        "services.wifi.pollIntervalMs",
        result
    );
}

void ConfigurationValidator::validateDateTime(
    const DateTimeConfig& config,
    ValidationResult& result
)
{
    validateString(
        config.timezone,
        sizeof(config.timezone),
        true,
        "services.dateTime.timezone",
        result
    );

    for (size_t i = 0;
         i < ConfigurationLimits::MaxNtpServers;
         ++i)
    {
        char path[
            ConfigurationLimits::MaxValidationPathLength + 1
        ]{};

        std::snprintf(
            path,
            sizeof(path),
            "services.dateTime.ntpServers[%u]",
            static_cast<unsigned>(i)
        );

        validateString(
            config.ntpServers[i],
            sizeof(config.ntpServers[i]),
            i == 0,
            path,
            result
        );
    }

    if (config.syncIntervalMs < 15000)
    {
        result.addError(
            ValidationErrorCode::ValueOutOfRange,
            "services.dateTime.syncIntervalMs",
            "NTP synchronization interval must be "
            "at least 15000 ms"
        );
    }
}

void ConfigurationValidator::validateAmbientLight(
    const AmbientLightConfig& config,
    ValidationResult& result
)
{
    if (config.sampleIntervalMs < AmbientLightConfig::ConversionTimeMs)
        result.addError(ValidationErrorCode::ValueOutOfRange, "sensors.ambientLight.sampleIntervalMs",
                        "Sample interval must allow a complete BH1750 conversion");
    validatePositive(config.retryIntervalMs, "sensors.ambientLight.retryIntervalMs", result);
    validatePositive(config.failureThreshold, "sensors.ambientLight.failureThreshold", result);

    if (config.staleTimeoutMs <= config.sampleIntervalMs)
        result.addError(ValidationErrorCode::ConflictingValues, "sensors.ambientLight.staleTimeoutMs",
                        "Stale timeout must exceed the sample interval");
}

void ConfigurationValidator::validatePresence(
    const PresenceConfig& config,
    ValidationResult& result
)
{
    validatePositive(config.retryIntervalMs, "sensors.presence.retryIntervalMs", result);
    validatePositive(config.staleTimeoutMs, "sensors.presence.staleTimeoutMs", result);
    validatePositive(config.failureThreshold, "sensors.presence.failureThreshold", result);
    if (config.inactivityTimeoutMs < PresenceConfig::MinInactivityTimeoutMs ||
        config.inactivityTimeoutMs > PresenceConfig::MaxInactivityTimeoutMs)
        result.addError(ValidationErrorCode::ValueOutOfRange, "sensors.presence.inactivityTimeoutMs",
                        "Presence inactivity timeout must be 30000 to 1800000 ms");
    if (config.dimBrightnessPercent < PresenceConfig::MinDimBrightnessPercent ||
        config.dimBrightnessPercent > PresenceConfig::MaxDimBrightnessPercent)
        result.addError(ValidationErrorCode::ValueOutOfRange, "sensors.presence.dimBrightnessPercent",
                        "Presence dim brightness must be 5 to 100 percent");
    if (config.inactiveMode != PresenceInactiveMode::Dimmed && config.inactiveMode != PresenceInactiveMode::Off)
        result.addError(ValidationErrorCode::InvalidEnumValue, "sensors.presence.inactiveMode",
                        "Expected dimmed or off");
}

void ConfigurationValidator::validateDisplayBrightness(
    const BrightnessConfig& config,
    ValidationResult& result
)
{
    if (config.mode != BrightnessMode::Manual &&
        config.mode != BrightnessMode::Automatic)
    {
        result.addError(
            ValidationErrorCode::InvalidEnumValue,
            "display.brightness.mode",
            "Unsupported brightness mode"
        );
    }

    if (config.manualPercent < 5 || config.manualPercent > 100)
        result.addError(ValidationErrorCode::ValueOutOfRange, "display.brightness.manualPercent",
                        "Manual brightness must be 5 to 100 percent");

    if (config.automaticCorrectionPercent < AutomaticCorrection::Minimum ||
        config.automaticCorrectionPercent > AutomaticCorrection::Maximum)
        result.addError(ValidationErrorCode::ValueOutOfRange, "display.brightness.automaticCorrectionPercent",
                        "Automatic correction must be 20 to 200 percent");

    if (config.gammaTenths < BrightnessConfig::MinGammaTenths ||
        config.gammaTenths > BrightnessConfig::MaxGammaTenths)
        result.addError(ValidationErrorCode::ValueOutOfRange, "display.brightness.gammaTenths",
                        "Gamma must be 10 to 30 tenths");

    if (config.minBrightnessPercent < 1 || config.maxBrightnessPercent > 100)
        result.addError(ValidationErrorCode::ValueOutOfRange, "display.brightness",
                        "Automatic limits must be within 1 to 100 percent");

    if (!config.filter.riseTimeConstantMs || !config.filter.fallTimeConstantMs ||
        config.filter.riseTimeConstantMs > ConfigurationLimits::MaxBrightnessFilterTimeMs ||
        config.filter.fallTimeConstantMs > ConfigurationLimits::MaxBrightnessFilterTimeMs)
        result.addError(ValidationErrorCode::ValueOutOfRange, "display.brightness.filter",
                        "Time constants must be 1 to 60000 ms");

    if (config.hysteresis.relativePercent > 100)
        result.addError(ValidationErrorCode::ValueOutOfRange, "display.brightness.hysteresis.relativePercent",
                        "Relative hysteresis must be 0 to 100 percent");

    if (config.minBrightnessPercent > config.maxBrightnessPercent)
    {
        result.addError(
            ValidationErrorCode::ConflictingValues,
            "display.brightness.minBrightnessPercent",
            "Minimum brightness must not exceed "
            "maximum brightness"
        );
    }
    else
    {
        if (config.fallbackBrightnessPercent < config.minBrightnessPercent ||
            config.fallbackBrightnessPercent > config.maxBrightnessPercent)
        {
            result.addError(
                ValidationErrorCode::ValueOutOfRange,
                "display.brightness.fallbackBrightnessPercent",
                "Fallback brightness must be within "
                "configured brightness limits"
            );
        }
    }

    validateBrightnessCurve(config, result);
}

void ConfigurationValidator::validateBrightnessCurve(
    const BrightnessConfig& config,
    ValidationResult& result
)
{
    if (config.curvePointCount < 2 ||
        config.curvePointCount >
            ConfigurationLimits::MaxBrightnessCurvePoints)
    {
        result.addError(
            ValidationErrorCode::InvalidArrayCount,
            "display.brightness.curve",
            "Brightness curve must contain "
            "between 2 and 16 points"
        );

        return;
    }

    for (size_t i = 0;
         i < config.curvePointCount;
         ++i)
    {
        const auto& point = config.curve[i];

        char path[
            ConfigurationLimits::MaxValidationPathLength + 1
        ]{};

        std::snprintf(
            path,
            sizeof(path),
            "display.brightness.curve[%u].lux",
            static_cast<unsigned>(i)
        );

        const bool validLux =
            std::isfinite(point.lux) &&
            point.lux >= 0.0f;

        if (!validLux)
        {
            result.addError(
                ValidationErrorCode::ValueOutOfRange,
                path,
                "Lux must be finite and non-negative"
            );
        }

        if (point.brightnessPercent > 100)
        {
            std::snprintf(path, sizeof(path), "display.brightness.curve[%u].brightnessPercent",
                          static_cast<unsigned>(i));
            result.addError(ValidationErrorCode::ValueOutOfRange, path,
                            "Curve brightness must be 0 to 100 percent");
        }

        if (i == 0)
        {
            continue;
        }

        const auto& previous = config.curve[i - 1];

        const bool validPreviousLux =
            std::isfinite(previous.lux) &&
            previous.lux >= 0.0f;

        if (validLux &&
            validPreviousLux &&
            point.lux <= previous.lux)
        {
            result.addError(
                ValidationErrorCode::InvalidOrdering,
                path,
                "Lux values must be strictly increasing"
            );
        }

        if (point.brightnessPercent < previous.brightnessPercent)
        {
            std::snprintf(
                path,
                sizeof(path),
                "display.brightness.curve[%u].brightnessPercent",
                static_cast<unsigned>(i)
            );

            result.addError(
                ValidationErrorCode::InvalidOrdering,
                path,
                "Brightness levels must be non-decreasing"
            );
        }
    }
}

void ConfigurationValidator::validateDisplaySequence(
    const DisplaySequenceConfig& config,
    ValidationResult& result
)
{
    if (config.entryCount == 0 ||
        config.entryCount >
            ConfigurationLimits::MaxDisplaySequenceEntries)
    {
        result.addError(
            ValidationErrorCode::InvalidArrayCount,
            "display.sequence",
            "Display sequence must contain "
            "between 1 and 32 entries"
        );

        return;
    }

    for (size_t i = 0;
         i < config.entryCount;
         ++i)
    {
        const auto& entry = config.entries[i];

        char path[
            ConfigurationLimits::MaxValidationPathLength + 1
        ]{};

        std::snprintf(
            path,
            sizeof(path),
            "display.sequence[%u].id",
            static_cast<unsigned>(i)
        );

        validateString(
            entry.id,
            sizeof(entry.id),
            true,
            path,
            result
        );

    }
}

void ConfigurationValidator::validateAppearance(
    const ViewAppearanceConfig& appearance, const char* path, ValidationResult& result)
{
    const auto& config = appearance.presentation;
    if (config.alignment > ContentAlignment::Right || config.overflow > ContentOverflow::Scroll ||
        config.scrollMode > ScrollMode::Bounce)
    {
        result.addError(ValidationErrorCode::InvalidEnumValue, path, "Unsupported presentation option");
    }

    char speedPath[ConfigurationLimits::MaxValidationPathLength + 1]{};
    std::snprintf(speedPath, sizeof(speedPath), "%s.scrollSpeed", path);
    validatePositive(config.scrollSpeed, speedPath, result);
}

void ConfigurationValidator::validateViews(
    const ViewsConfig& config,
    ValidationResult& result
)
{
    const auto appearances = config.appearances();
    for (size_t i = 0; i < appearances.size(); ++i)
    {
        if (appearances[i]->backgroundType > BackgroundType::Animated ||
            !EffectRegistry::find(appearances[i]->animation.effect) ||
            appearances[i]->animation.speed < 1 || appearances[i]->animation.speed > 100)
        {
            char path[ConfigurationLimits::MaxValidationPathLength + 1]{};
            std::snprintf(path, sizeof(path), "display.views.%s.appearance.background", NormalViewIds[i]);
            result.addError(ValidationErrorCode::InvalidEnumValue, path, "Unsupported background option");
        }
    }
    bool available = false;
    for (const auto mode : config.modes())
    {
        if (!validViewMode(mode))
            result.addError(ValidationErrorCode::InvalidEnumValue, "display.views", "Unknown view mode");
        available |= validViewMode(mode) && mode != ViewMode::Off;
    }
    if (!available)
        result.addError(ValidationErrorCode::ConflictingValues, "display.views",
                        "At least one normal view must be available");

    validateAppearance(config.time.appearance, "display.views.time.appearance", result);
    validateAppearance(config.date.appearance, "display.views.date.appearance", result);
    validateAppearance(config.indoor.appearance, "display.views.indoor.appearance", result);
    validateAppearance(config.humidity.appearance, "display.views.humidity.appearance", result);
    validateAppearance(config.pressure.appearance, "display.views.pressure.appearance", result);
    validateAppearance(config.outdoor.appearance, "display.views.outdoor.appearance", result);
    if (!config.indoor.foreground.valid())
        result.addError(ValidationErrorCode::InvalidValue, "display.views.indoor.temperatureGradient",
                        "Temperature anchors must increase within -100 to 150 Celsius");
    if (!config.outdoor.foreground.valid())
        result.addError(ValidationErrorCode::InvalidValue, "display.views.outdoor.temperatureGradient",
                        "Temperature anchors must increase within -100 to 150 Celsius");
    validateAppearance(config.text.appearance, "display.views.text.appearance", result);
    validateAppearance(config.copyright.appearance, "display.views.copyright.appearance", result);

    const ViewDurationConfig durations[] = {config.time.duration, config.date.duration,
        config.indoor.duration, config.outdoor.duration, config.text.duration,
         config.humidity.duration, config.pressure.duration, config.copyright.duration};
    for (size_t i = 0; i < NormalViewCount; ++i)
    {
        const auto& duration = durations[i];
        char path[ConfigurationLimits::MaxValidationPathLength + 1];
        if (duration.policy > ViewDurationPolicy::Extended)
        {
            std::snprintf(path, sizeof(path), "display.views.%s.durationPolicy", NormalViewIds[i]);
            result.addError(ValidationErrorCode::InvalidEnumValue, path, "Unknown view duration policy");
        }
        if (!duration.maximumDurationMs || duration.maximumDurationMs < duration.minimumDurationMs)
        {
            std::snprintf(path, sizeof(path), "display.views.%s.maximumDurationMs", NormalViewIds[i]);
            result.addError(ValidationErrorCode::ValueOutOfRange, path,
                            "Maximum duration must be positive and at least the minimum duration");
        }
    }

    // Every byte value is valid for appearance channels and brightness.
    // The JSON reader checks those bounds before narrowing.
    validateTextView(
        config.text.text,
        sizeof(config.text.text),
        "display.views.text.text",
        result
    );
    validateTextView(
        config.copyright.text,
        sizeof(config.copyright.text),
        "display.views.copyright.text",
        result
    );
}

void ConfigurationValidator::validateTextView(
    const char* text,
    size_t capacity,
    const char* path,
    ValidationResult& result
)
{
    if (validateString(text, capacity, false, path, result) && !isValidUtf8(text, capacity))
    {
        result.addError(ValidationErrorCode::InvalidString, path, "Text must contain valid UTF-8");
    }
}

bool ConfigurationValidator::isValidUtf8(
    const char* value,
    size_t capacity
)
{
    if (value == nullptr || capacity == 0)
    {
        return false;
    }

    size_t i = 0;

    while (i < capacity)
    {
        const uint8_t first =
            static_cast<uint8_t>(value[i++]);

        // Null terminator.

        if (first == 0)
        {
            return true;
        }

        // Single-byte ASCII character.

        if (first <= 0x7F)
        {
            continue;
        }

        uint32_t codePoint = 0;
        uint32_t minimumCodePoint = 0;
        size_t continuationCount = 0;

        if ((first & 0xE0) == 0xC0)
        {
            codePoint = first & 0x1F;
            minimumCodePoint = 0x80;
            continuationCount = 1;
        }
        else if ((first & 0xF0) == 0xE0)
        {
            codePoint = first & 0x0F;
            minimumCodePoint = 0x800;
            continuationCount = 2;
        }
        else if ((first & 0xF8) == 0xF0)
        {
            codePoint = first & 0x07;
            minimumCodePoint = 0x10000;
            continuationCount = 3;
        }
        else
        {
            return false;
        }

        if (continuationCount > capacity - i)
        {
            return false;
        }

        for (size_t j = 0;
             j < continuationCount;
             ++j)
        {
            const uint8_t next =
                static_cast<uint8_t>(value[i++]);

            if ((next & 0xC0) != 0x80)
            {
                return false;
            }

            codePoint =
                (codePoint << 6) |
                (next & 0x3F);
        }

        // Reject overlong encodings.

        if (codePoint < minimumCodePoint)
        {
            return false;
        }

        // Reject UTF-16 surrogate code points.

        if (codePoint >= 0xD800 &&
            codePoint <= 0xDFFF)
        {
            return false;
        }

        // Reject values outside the Unicode range.

        if (codePoint > 0x10FFFF)
        {
            return false;
        }
    }

    // No null terminator found.

    return false;
}

void ConfigurationValidator::validateDisplay(
    const DisplayConfig& config,
    ValidationResult& result
)
{
    validatePositive(config.manualViewTimeoutMs, "display.manualViewTimeoutMs", result);

    validatePositive(config.overlays.settings.inactivityTimeoutMs, "display.overlays.settings.inactivityTimeoutMs", result);
    validateAppearance(config.overlays.settings.appearance, "display.overlays.settings.appearance", result);
    validatePositive(config.overlays.brightness.durationMs, "display.overlays.brightness.durationMs", result);
    validateAppearance(config.overlays.brightness.appearance, "display.overlays.brightness.appearance", result);

    if (config.dateFormat != DateFormat::DayMonth &&
        config.dateFormat != DateFormat::MonthDay)
    {
        result.addError(
            ValidationErrorCode::InvalidEnumValue,
            "display.dateFormat",
            "Unsupported date format"
        );
    }

    validateDisplayBrightness(
        config.brightness,
        result
    );


    validateDisplaySequence(
        config.sequence,
        result
    );

    validateViews(config.views, result);
    if (config.appearance.backgroundType > BackgroundType::Animated ||
        !EffectRegistry::find(config.appearance.animation.effect) ||
        config.appearance.animation.speed < 1 || config.appearance.animation.speed > 100)
        result.addError(ValidationErrorCode::InvalidEnumValue, "display.appearance.background",
                        "Unsupported background option");

    const auto modes = config.views.modes();
    for (size_t i = 0; i < NormalViewCount; ++i)
    {
        if (modes[i] != ViewMode::Auto)
            continue;
        bool found = false;
        for (size_t j = 0; j < config.sequence.entryCount &&
                           j < ConfigurationLimits::MaxDisplaySequenceEntries; ++j)
        {
            const auto& entry = config.sequence.entries[j];
            found |= entry.durationMs > 0 &&
                     std::strncmp(entry.id, NormalViewIds[i], sizeof(entry.id)) == 0;
        }
        if (!found)
        {
            char path[ConfigurationLimits::MaxValidationPathLength + 1];
            std::snprintf(path, sizeof(path), "display.views.%s.mode", NormalViewIds[i]);
            result.addError(ValidationErrorCode::ConflictingValues, path,
                            "Auto view requires a sequence entry with positive duration");
        }
    }
}

void ConfigurationValidator::validateViewReferences(
    const DisplaySequenceConfig& config,
    const ViewRegistry& viewRegistry,
    ValidationResult& result
)
{
    // Invalid counts have already been reported
    // by structural validation.

    if (config.entryCount == 0 ||
        config.entryCount >
            ConfigurationLimits::MaxDisplaySequenceEntries)
    {
        return;
    }

    for (size_t i = 0;
         i < config.entryCount;
         ++i)
    {
        const auto& entry = config.entries[i];

        // Skip malformed identifiers.
        // Structural validation has already
        // reported these errors.

        if (entry.id[0] == '\0' ||
            std::memchr(
                entry.id,
                '\0',
                sizeof(entry.id)
            ) == nullptr)
        {
            continue;
        }

        if (viewRegistry.findView(entry.id) == nullptr)
        {
            char path[
                ConfigurationLimits::MaxValidationPathLength + 1
            ]{};

            char message[
                ConfigurationLimits::MaxValidationMessageLength + 1
            ]{};

            std::snprintf(
                path,
                sizeof(path),
                "display.sequence[%u].id",
                static_cast<unsigned>(i)
            );

            std::snprintf(
                message,
                sizeof(message),
                "View '%s' is not registered",
                entry.id
            );

            result.addError(
                ValidationErrorCode::UnknownReference,
                path,
                message
            );
        }
    }
}
