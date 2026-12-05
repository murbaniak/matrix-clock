#include <cstring>
#include <cstdio>
#include <cmath>

#include "ConfigurationValidator.h"
#include "../display/ViewRegistry.h"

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

    validateDisplay(config.display, result);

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

    if (validateString(location.postalCode, sizeof(location.postalCode),
                       !location.resolved, "device.location.postalCode", result) &&
        location.postalCode[0])
    {
        bool valid = true;
        bool hasAlnum = false;
        for (const unsigned char ch : location.postalCode)
        {
            if (!ch)
                break;
            const bool alnum = (ch >= '0' && ch <= '9') ||
                (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z');
            hasAlnum |= alnum;
            valid &= alnum || ch == ' ' || ch == '-' || ch == '.';
        }
        if (!valid || !hasAlnum)
            result.addError(ValidationErrorCode::InvalidString, "device.location.postalCode",
                            "Expected letters or digits with optional spaces, hyphens or periods");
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


    validatePresence(config.presence, result);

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
    validateString(
        config.ssid,
        sizeof(config.ssid),
        config.enabled,
        "services.wifi.ssid",
        result
    );

    if (config.channel > 13)
    {
        result.addError(
            ValidationErrorCode::ValueOutOfRange,
            "services.wifi.channel",
            "Wi-Fi channel must be between 0 and 13"
        );
    }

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
    validatePositive(
        config.pollIntervalMs,
        "services.presence.pollIntervalMs",
        result
    );

    if (config.unavailableTimeoutMs <=
        config.pollIntervalMs)
    {
        result.addError(
            ValidationErrorCode::ConflictingValues,
            "services.presence.unavailableTimeoutMs",
            "Unavailability timeout must exceed "
            "the polling interval"
        );
    }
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

void ConfigurationValidator::validateDisplayPresence(
    const DisplayPresenceConfig& config,
    ValidationResult& result
)
{
    if (config.dimming.brightnessPercent == 0 ||
        config.dimming.brightnessPercent > 100)
    {
        result.addError(
            ValidationErrorCode::ValueOutOfRange,
            "display.presence.dimming.brightnessPercent",
            "Dimming brightness must be "
            "between 1 and 100 percent"
        );
    }

    if (config.dimming.enabled &&
        config.switchOff.enabled &&
        config.switchOff.timeoutMs <=
            config.dimming.timeoutMs)
    {
        result.addError(
            ValidationErrorCode::ConflictingValues,
            "display.presence.switchOff.timeoutMs",
            "Switch-off timeout must exceed "
            "dimming timeout"
        );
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

void ConfigurationValidator::validatePresentation(
    const ContentPresentationConfig& config, const char* path, ValidationResult& result)
{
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

    validatePresentation(config.time.appearance.presentation, "display.views.time", result);
    validatePresentation(config.date.appearance.presentation, "display.views.date", result);
    validatePresentation(config.indoor.appearance.presentation, "display.views.indoor", result);
    validatePresentation(config.outdoor.appearance.presentation, "display.views.outdoor", result);
    validatePresentation(config.scrolling.appearance.presentation, "display.views.scrolling", result);

    const ViewDurationConfig durations[] = {config.time.duration, config.date.duration,
        config.indoor.duration, config.outdoor.duration, config.scrolling.duration};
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
    validateDateView(
        config.date,
        result
    );

    validateTemperatureView(
        config.indoor,
        "display.views.indoor",
        result
    );

    validateTemperatureView(
        config.outdoor,
        "display.views.outdoor",
        result
    );

    validateScrollingTextView(
        config.scrolling,
        result
    );
}

void ConfigurationValidator::validateDateView(
    const DateViewConfig& config,
    ValidationResult& result
)
{
    if (config.format != DateFormat::DayMonth &&
        config.format != DateFormat::MonthDay)
    {
        result.addError(
            ValidationErrorCode::InvalidEnumValue,
            "display.views.date.format",
            "Unsupported date format"
        );
    }
}

void ConfigurationValidator::validateTemperatureView(
    const TemperatureViewConfig& config,
    const char* path,
    ValidationResult& result
)
{
    if (config.unit != TemperatureUnit::Celsius &&
        config.unit != TemperatureUnit::Fahrenheit)
    {
        char propertyPath[
            ConfigurationLimits::MaxValidationPathLength + 1
        ]{};

        std::snprintf(
            propertyPath,
            sizeof(propertyPath),
            "%s.unit",
            path
        );

        result.addError(
            ValidationErrorCode::InvalidEnumValue,
            propertyPath,
            "Unsupported temperature unit"
        );
    }
}

void ConfigurationValidator::validateScrollingTextView(
    const ScrollingTextViewConfig& config,
    ValidationResult& result
)
{
    if (validateString(
            config.text,
            sizeof(config.text),
            true,
            "display.views.scrolling.text",
            result))
    {
        if (!isValidUtf8(
                config.text,
                sizeof(config.text)))
        {
            result.addError(
                ValidationErrorCode::InvalidString,
                "display.views.scrolling.text",
                "Text must contain valid UTF-8"
            );
        }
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

    validatePositive(config.settingsMenu.inactivityTimeoutMs, "display.settingsMenu.inactivityTimeoutMs", result);
    validatePresentation(config.settingsMenu.appearance.presentation, "display.settingsMenu.appearance", result);
    validatePositive(config.brightnessOverlay.durationMs, "display.brightnessOverlay.durationMs", result);
    validatePresentation(config.brightnessOverlay.appearance.presentation, "display.brightnessOverlay", result);

    validateDisplayBrightness(
        config.brightness,
        result
    );

    validateDisplayPresence(
        config.presence,
        result
    );

    validateDisplaySequence(
        config.sequence,
        result
    );

    validateViews(config.views, result);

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
