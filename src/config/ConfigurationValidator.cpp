#include <cstring>
#include <cstdio>
#include <cmath>

#include "ConfigurationValidator.h"
#include "../display/ViewRegistry.h"

bool ConfigurationValidator::validate(
    const ApplicationConfig& config,
    ValidationResult& result
)
{
    result.clear();

    validateSchemaVersion(config, result);

    validateDevice(config.device, result);

    validateServices(config.services, result);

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
}

void ConfigurationValidator::validateServices(
    const ServicesConfig& config,
    ValidationResult& result
)
{
    validateWiFi(config.wifi, result);

    validateDateTime(config.dateTime, result);

    validateAmbientLight(config.ambientLight, result);

    validatePresence(config.presence, result);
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
    validatePositive(
        config.pollIntervalMs,
        "services.ambientLight.pollIntervalMs",
        result
    );

    if (config.unavailableTimeoutMs <=
        config.pollIntervalMs)
    {
        result.addError(
            ValidationErrorCode::ConflictingValues,
            "services.ambientLight.unavailableTimeoutMs",
            "Unavailability timeout must exceed "
            "the polling interval"
        );
    }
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

    if (config.minimumLevel > config.maximumLevel)
    {
        result.addError(
            ValidationErrorCode::ConflictingValues,
            "display.brightness.minimumLevel",
            "Minimum brightness must not exceed "
            "maximum brightness"
        );
    }
    else
    {
        if (config.manualLevel < config.minimumLevel ||
            config.manualLevel > config.maximumLevel)
        {
            result.addError(
                ValidationErrorCode::ValueOutOfRange,
                "display.brightness.manualLevel",
                "Manual brightness must be within "
                "configured brightness limits"
            );
        }

        if (config.fallbackLevel < config.minimumLevel ||
            config.fallbackLevel > config.maximumLevel)
        {
            result.addError(
                ValidationErrorCode::ValueOutOfRange,
                "display.brightness.fallbackLevel",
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

        if (point.level < previous.level)
        {
            std::snprintf(
                path,
                sizeof(path),
                "display.brightness.curve[%u].level",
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

    size_t enabledCount = 0;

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

        std::snprintf(
            path,
            sizeof(path),
            "display.sequence[%u].durationMs",
            static_cast<unsigned>(i)
        );

        validatePositive(
            entry.durationMs,
            path,
            result
        );

        if (entry.enabled)
        {
            ++enabledCount;
        }
    }

    if (enabledCount == 0)
    {
        result.addError(
            ValidationErrorCode::ConflictingValues,
            "display.sequence",
            "At least one display sequence entry "
            "must be enabled"
        );
    }
}

void ConfigurationValidator::validateViews(
    const ViewsConfig& config,
    ValidationResult& result
)
{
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

    validatePositive(
        config.pixelsPerSecond,
        "display.views.scrolling.pixelsPerSecond",
        result
    );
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

    validateViews(
        config.views,
        result
    );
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