#include "DiagnosticsConfig.h"

#include "ConfigurationTest.h"

#if DIAGNOSTICS_LEVEL >= 1
#include <Arduino.h>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include "../config/ApplicationConfig.h"
#include "../config/ConfigurationDefaults.h"
#include "../config/ConfigurationValidator.h"
#include "../config/ConfigurationManager.h"
#include "../display/ViewRegistry.h"

namespace
{
unsigned passedCount = 0;
unsigned failedCount = 0;
bool record(bool passed)
{
    if (passed) ++passedCount;
    else ++failedCount;
    return passed;
}

void testConfigurationValidation(
    ApplicationConfig& config, ValidationResult& result
)
{

    Serial.println("[CONFIG TEST] Validation infrastructure");

    // Test 1: Valid schema version.

    bool valid = ConfigurationValidator::validate(
        config,
        result
    );

    if (!record(valid && result.errorCount() == 0))
    {
        Serial.println("[CONFIG TEST] Valid schema: FAIL");
    }

    // Test 2: Invalid schema version.

    const uint16_t originalVersion =
        config.schemaVersion;

    config.schemaVersion = 99;

    valid = ConfigurationValidator::validate(
        config,
        result
    );

    if (!record(!valid && result.errorCount() == 1))
    {
        Serial.println("[CONFIG TEST] Invalid schema: FAIL");
    }

    const auto* error = result.getError(0);

    if (error != nullptr)
    {
        Serial.printf(
            "[CONFIG TEST] Error: %s - %s\r\n",
            error->path,
            error->message
        );
    }

    // Test 3: Restore configuration and revalidate.

    config.schemaVersion = originalVersion;

    valid = ConfigurationValidator::validate(
        config,
        result
    );

    if (!record(valid && result.errorCount() == 0))
    {
        Serial.println("[CONFIG TEST] Restored schema: FAIL");
    }

    // Test 4: Error storage capacity.

    result.clear();

    for (size_t i = 0;
         i < ValidationResult::capacity() + 4;
         ++i)
    {
        result.addError(
            ValidationErrorCode::InvalidValue,
            "test.property",
            "Test validation error"
        );
    }

    if (!record(result.errorCount() == 16 &&
        result.totalErrorCount() == 20 &&
        result.isTruncated() &&
        !result.isValid()))
    {
        Serial.println("[CONFIG TEST] Error capacity: FAIL");
    }

    // Test 5: Out-of-range access.

    if (!record(result.getError(result.errorCount()) == nullptr))
    {
        Serial.println("[CONFIG TEST] Out-of-range access: FAIL");
    }

    // Test 6: Clear validation result.

    result.clear();

    if (!record(result.isValid() &&
        result.errorCount() == 0 &&
        result.totalErrorCount() == 0 &&
        !result.isTruncated() &&
        result.getError(0) == nullptr))
    {
        Serial.println("[CONFIG TEST] Clear result: FAIL");
    }

    Serial.printf(
        "[CONFIG TEST] ValidationError size: %u bytes\r\n",
        static_cast<unsigned>(
            sizeof(ValidationError))
    );

    Serial.printf(
        "[CONFIG TEST] ValidationResult size: %u bytes\r\n",
        static_cast<unsigned>(
            sizeof(ValidationResult))
    );
}

#if DIAGNOSTICS_LEVEL >= 2
void testServiceConfigurationValidation(ApplicationConfig& config, ValidationResult& result)
{

    Serial.println(
        "[CONFIG TEST] Device and service validation"
    );

    auto expect = [](const char* name, bool passed)
    {
        if (!record(passed))
        {
            Serial.printf("[CONFIG TEST] FAIL: %s\r\n", name);
        }
    };

    auto reset = [&]()
    {
        ConfigurationDefaults::apply(
            config,
            ConfigurationProfile::Production
        );
    };

    auto hasError = [&](const char* path,
                        ValidationErrorCode code)
    {
        for (size_t i = 0;
             i < result.errorCount();
             ++i)
        {
            const auto* error = result.getError(i);

            if (error != nullptr &&
                error->code == code &&
                std::strcmp(error->path, path) == 0)
            {
                return true;
            }
        }

        return false;
    };

    // Test 1: Production defaults.

    reset();

    expect(
        "Production defaults",
        ConfigurationValidator::validate(config, result)
    );

    // Test 2: Wokwi defaults.

    ConfigurationDefaults::apply(
        config,
        ConfigurationProfile::Wokwi
    );

    expect(
        "Wokwi defaults",
        ConfigurationValidator::validate(config, result)
    );

    // Test 3: Empty device name.

    reset();

    config.device.name[0] = '\0';

    expect(
        "Empty device name",
        !ConfigurationValidator::validate(config, result) &&
        hasError(
            "device.name",
            ValidationErrorCode::RequiredValueMissing
        )
    );

    // Test 4: Missing string terminator.

    reset();

    std::memset(
        config.device.name,
        'X',
        sizeof(config.device.name)
    );

    expect(
        "Unterminated device name",
        !ConfigurationValidator::validate(config, result) &&
        hasError(
            "device.name",
            ValidationErrorCode::InvalidString
        )
    );

    // Test 5: Wi-Fi enabled without SSID.

    reset();

    config.services.wifi.enabled = true;

    expect(
        "Missing Wi-Fi SSID",
        !ConfigurationValidator::validate(config, result) &&
        hasError(
            "services.wifi.ssid",
            ValidationErrorCode::RequiredValueMissing
        )
    );

    // Test 6: Invalid Wi-Fi channel.

    reset();

    config.services.wifi.channel = 14;

    expect(
        "Invalid Wi-Fi channel",
        !ConfigurationValidator::validate(config, result) &&
        hasError(
            "services.wifi.channel",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 7: Invalid Wi-Fi polling interval.

    reset();

    config.services.wifi.pollIntervalMs = 0;

    expect(
        "Invalid Wi-Fi polling interval",
        !ConfigurationValidator::validate(config, result) &&
        hasError(
            "services.wifi.pollIntervalMs",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 8: Missing timezone.

    reset();

    config.services.dateTime.timezone[0] = '\0';

    expect(
        "Missing timezone",
        !ConfigurationValidator::validate(config, result) &&
        hasError(
            "services.dateTime.timezone",
            ValidationErrorCode::RequiredValueMissing
        )
    );

    // Test 9: Missing primary NTP server.

    reset();

    config.services.dateTime.ntpServers[0][0] = '\0';

    expect(
        "Missing primary NTP server",
        !ConfigurationValidator::validate(config, result) &&
        hasError(
            "services.dateTime.ntpServers[0]",
            ValidationErrorCode::RequiredValueMissing
        )
    );

    // Test 10: Optional NTP servers.

    reset();

    config.services.dateTime.ntpServers[1][0] = '\0';
    config.services.dateTime.ntpServers[2][0] = '\0';

    expect(
        "Optional NTP servers",
        ConfigurationValidator::validate(config, result)
    );

    // Test 11: Invalid NTP synchronization interval.

    reset();

    config.services.dateTime.syncIntervalMs = 1000;

    expect(
        "Invalid NTP synchronization interval",
        !ConfigurationValidator::validate(config, result) &&
        hasError(
            "services.dateTime.syncIntervalMs",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 12: Invalid ambient light failure threshold.

    reset();

    config.sensors.ambientLight.failureThreshold = 0;

    expect(
        "Invalid ambient light failure threshold",
        !ConfigurationValidator::validate(config, result) &&
        hasError("sensors.ambientLight.failureThreshold", ValidationErrorCode::ValueOutOfRange)
    );

    // Test 13: Invalid ambient light timeout.

    reset();

    config.sensors.ambientLight.staleTimeoutMs =
        config.sensors.ambientLight.sampleIntervalMs;

    expect(
        "Invalid ambient light timeout",
        !ConfigurationValidator::validate(config, result) &&
        hasError(
            "sensors.ambientLight.staleTimeoutMs",
            ValidationErrorCode::ConflictingValues
        )
    );

    // Test 14: Invalid presence timeout.

    reset();

    config.services.presence.unavailableTimeoutMs =
        config.services.presence.pollIntervalMs;

    expect(
        "Invalid presence timeout",
        !ConfigurationValidator::validate(config, result) &&
        hasError(
            "services.presence.unavailableTimeoutMs",
            ValidationErrorCode::ConflictingValues
        )
    );

    // Test 15: Multiple simultaneous errors.

    reset();

    config.device.name[0] = '\0';
    config.services.wifi.channel = 255;
    config.services.dateTime.syncIntervalMs = 0;

    expect(
        "Multiple simultaneous errors",
        !ConfigurationValidator::validate(config, result) &&
        result.errorCount() == 3 &&
        result.totalErrorCount() == 3 &&
        !result.isTruncated()
    );

    // Test 16: Restore valid configuration.

    reset();

    expect(
        "Restored configuration",
        ConfigurationValidator::validate(config, result) &&
        result.errorCount() == 0
    );
}

void testDisplayBrightnessValidation(ApplicationConfig& config, ValidationResult& result)
{

    Serial.println(
        "[CONFIG TEST] Display brightness and presence"
    );

    auto expect = [](const char* name, bool passed)
    {
        if (!record(passed))
        {
            Serial.printf("[CONFIG TEST] FAIL: %s\r\n", name);
        }
    };

    auto reset = [&]()
    {
        ConfigurationDefaults::apply(
            config,
            ConfigurationProfile::Production
        );
    };

    auto hasError = [&](const char* path,
                        ValidationErrorCode code)
    {
        for (size_t i = 0;
             i < result.errorCount();
             ++i)
        {
            const auto* error = result.getError(i);

            if (error != nullptr &&
                error->code == code &&
                std::strcmp(error->path, path) == 0)
            {
                return true;
            }
        }

        return false;
    };

    auto valid = [&]()
    {
        return ConfigurationValidator::validate(
            config,
            result
        );
    };

    auto invalid = [&](const char* path,
                       ValidationErrorCode code)
    {
        return !valid() && hasError(path, code);
    };

    auto& brightness = config.display.brightness;
    auto& presence = config.display.presence;

    // Test 1: Factory defaults.

    reset();

    expect("Default display configuration", valid());

    // Test 2: Invalid brightness mode.

    reset();

    brightness.mode = static_cast<BrightnessMode>(255);

    expect(
        "Invalid brightness mode",
        invalid(
            "display.brightness.mode",
            ValidationErrorCode::InvalidEnumValue
        )
    );

    for (const uint8_t correction : {19, 20, 25, 200, 201})
    {
        reset();
        brightness.automaticCorrectionPercent = correction;
        const bool inRange = correction == 20 || correction == 25 || correction == 200;
        expect("Automatic correction range preserves off-grid values",
               inRange ? valid() : invalid("display.brightness.automaticCorrectionPercent",
                                            ValidationErrorCode::ValueOutOfRange));
    }

    // Test 3: Inconsistent brightness limits.

    reset();

    brightness.minBrightnessPercent = 90;
    brightness.maxBrightnessPercent = 50;

    expect(
        "Inconsistent brightness limits",
        invalid(
            "display.brightness.minBrightnessPercent",
            ValidationErrorCode::ConflictingValues
        )
    );

    // Test 4: Manual brightness outside limits.

    reset();

    brightness.manualPercent = 0;

    expect(
        "Manual brightness outside limits",
        invalid(
            "display.brightness.manualPercent",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 5: Fallback brightness outside limits.

    reset();

    brightness.fallbackBrightnessPercent = 0;

    expect(
        "Fallback brightness outside limits",
        invalid(
            "display.brightness.fallbackBrightnessPercent",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 6: Zero automatic minimum rejected.

    reset();

    brightness.minBrightnessPercent = 0;
    brightness.fallbackBrightnessPercent = 0;

    expect("Zero automatic brightness rejected", !valid());

    reset();
    brightness.filter.riseTimeConstantMs = 0;
    expect("Reject zero EMA time constant",
           invalid("display.brightness.filter", ValidationErrorCode::ValueOutOfRange));
    reset();
    brightness.filter.fallTimeConstantMs = ConfigurationLimits::MaxBrightnessFilterTimeMs + 1;
    expect("Reject excessive EMA time constant",
           invalid("display.brightness.filter", ValidationErrorCode::ValueOutOfRange));
    reset();
    brightness.hysteresis.relativePercent = 101;
    expect("Reject excessive relative hysteresis",
           invalid("display.brightness.hysteresis.relativePercent", ValidationErrorCode::ValueOutOfRange));

    // Test 7: Immediate brightness transition.

    reset();

    brightness.transitionMs = 0;
    brightness.hysteresis.absoluteLevels = 0;

    expect("Immediate brightness transition", valid());

    // Test 8: Insufficient curve points.

    reset();

    brightness.curvePointCount = 1;

    expect(
        "Insufficient curve points",
        invalid(
            "display.brightness.curve",
            ValidationErrorCode::InvalidArrayCount
        )
    );

    // Test 9: Excessive curve points.

    reset();

    brightness.curvePointCount = 255;

    expect(
        "Excessive curve points",
        invalid(
            "display.brightness.curve",
            ValidationErrorCode::InvalidArrayCount
        )
    );

    // Test 10: Negative lux.

    reset();

    brightness.curve[0].lux = -1.0f;

    expect(
        "Negative lux",
        invalid(
            "display.brightness.curve[0].lux",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 11: NaN lux.

    reset();

    brightness.curve[1].lux =
        std::numeric_limits<float>::quiet_NaN();

    expect(
        "NaN lux",
        invalid(
            "display.brightness.curve[1].lux",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 12: Infinite lux.

    reset();

    brightness.curve[1].lux =
        std::numeric_limits<float>::infinity();

    expect(
        "Infinite lux",
        invalid(
            "display.brightness.curve[1].lux",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 13: Duplicate lux.

    reset();

    brightness.curve[1].lux =
        brightness.curve[0].lux;

    expect(
        "Duplicate lux",
        invalid(
            "display.brightness.curve[1].lux",
            ValidationErrorCode::InvalidOrdering
        )
    );

    // Test 14: Decreasing lux.

    reset();

    brightness.curve[2].lux = 1.0f;

    expect(
        "Decreasing lux",
        invalid(
            "display.brightness.curve[2].lux",
            ValidationErrorCode::InvalidOrdering
        )
    );

    // Test 15: Decreasing brightness.

    reset();

    brightness.curve[2].brightnessPercent = 1;

    expect(
        "Decreasing curve brightness",
        invalid(
            "display.brightness.curve[2].brightnessPercent",
            ValidationErrorCode::InvalidOrdering
        )
    );

    // Test 16: Equal brightness levels permitted.

    reset();

    brightness.curve[2].brightnessPercent =
        brightness.curve[1].brightnessPercent;

    expect("Equal curve brightness levels", valid());

    // Test 17: Curve outside brightness limits.

    reset();

    brightness.minBrightnessPercent = 10;
    brightness.maxBrightnessPercent = 100;

    expect("Curve clamping permitted", valid());

    // Test 18: Zero dimming percentage.

    reset();

    presence.dimming.brightnessPercent = 0;

    expect(
        "Zero dimming percentage",
        invalid(
            "display.presence.dimming.brightnessPercent",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 19: Excessive dimming percentage.

    reset();

    presence.dimming.brightnessPercent = 101;

    expect(
        "Excessive dimming percentage",
        invalid(
            "display.presence.dimming.brightnessPercent",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 20: Equal absence timeouts.

    reset();

    presence.switchOff.timeoutMs =
        presence.dimming.timeoutMs;

    expect(
        "Equal absence timeouts",
        invalid(
            "display.presence.switchOff.timeoutMs",
            ValidationErrorCode::ConflictingValues
        )
    );

    // Test 21: Switch-off before dimming.

    reset();

    presence.switchOff.timeoutMs = 1000;

    expect(
        "Switch-off before dimming",
        invalid(
            "display.presence.switchOff.timeoutMs",
            ValidationErrorCode::ConflictingValues
        )
    );

    // Test 22: Immediate dimming.

    reset();

    presence.dimming.timeoutMs = 0;

    expect("Immediate dimming", valid());

    // Test 23: Immediate switch-off without dimming.

    reset();

    presence.dimming.enabled = false;
    presence.switchOff.timeoutMs = 0;

    expect("Immediate switch-off", valid());

    // Test 24: Both presence actions disabled.

    reset();

    presence.dimming.enabled = false;
    presence.switchOff.enabled = false;

    expect("Both presence actions disabled", valid());

    // Test 25: Restore configuration.

    reset();

    expect(
        "Restored display configuration",
        valid() && result.errorCount() == 0
    );
}

void testDisplaySequenceValidation(ApplicationConfig& config, ValidationResult& result)
{

    Serial.println(
        "[CONFIG TEST] Display sequence validation"
    );

    auto expect = [](const char* name, bool passed)
    {
        if (!record(passed))
        {
            Serial.printf("[CONFIG TEST] FAIL: %s\r\n", name);
        }
    };

    auto reset = [&]()
    {
        ConfigurationDefaults::apply(
            config,
            ConfigurationProfile::Production
        );
    };

    auto hasError = [&](const char* path,
                        ValidationErrorCode code)
    {
        for (size_t i = 0;
             i < result.errorCount();
             ++i)
        {
            const auto* error = result.getError(i);

            if (error != nullptr &&
                error->code == code &&
                std::strcmp(error->path, path) == 0)
            {
                return true;
            }
        }

        return false;
    };

    auto valid = [&]()
    {
        return ConfigurationValidator::validate(
            config,
            result
        );
    };

    auto invalid = [&](const char* path,
                       ValidationErrorCode code)
    {
        return !valid() && hasError(path, code);
    };

    auto& sequence = config.display.sequence;

    // Test 1: Default sequence.

    reset();

    expect("Default sequence", valid());

    // Test 2: Empty sequence.

    reset();

    sequence.entryCount = 0;

    expect(
        "Empty sequence",
        invalid(
            "display.sequence",
            ValidationErrorCode::InvalidArrayCount
        )
    );

    // Test 3: Excessive entry count.

    reset();

    sequence.entryCount =
        ConfigurationLimits::MaxDisplaySequenceEntries + 1;

    expect(
        "Excessive entry count",
        invalid(
            "display.sequence",
            ValidationErrorCode::InvalidArrayCount
        )
    );

    // Test 4: Malformed entry count.

    reset();

    sequence.entryCount = 255;

    expect(
        "Malformed entry count",
        invalid(
            "display.sequence",
            ValidationErrorCode::InvalidArrayCount
        )
    );

    // Test 5: Empty view identifier.

    reset();

    sequence.entries[0].id[0] = '\0';

    expect(
        "Empty view identifier",
        invalid(
            "display.sequence[0].id",
            ValidationErrorCode::RequiredValueMissing
        )
    );

    // Test 6: Unterminated view identifier.

    reset();

    std::memset(
        sequence.entries[1].id,
        'X',
        sizeof(sequence.entries[1].id)
    );

    expect(
        "Unterminated view identifier",
        invalid(
            "display.sequence[1].id",
            ValidationErrorCode::InvalidString
        )
    );

    reset();
    sequence.entries[2].durationMs = 0;
    expect("Auto view requires a positive slot",
           invalid("display.views.indoor.mode", ValidationErrorCode::ConflictingValues));
    config.display.views.indoor.mode = ViewMode::Manual;
    expect("Manual zero-duration entry", valid());

    config.display.views.setModes({ViewMode::Manual, ViewMode::Manual, ViewMode::Manual,
                                   ViewMode::Manual, ViewMode::Manual});
    for (size_t i = 0; i < sequence.entryCount; ++i)
        sequence.entries[i].durationMs = 0;
    expect("All manual entries", valid());

    reset();
    sequence.entries[0].durationMs = 1;
    expect("Minimum positive duration", valid());

    reset();
    sequence.entries[1] = sequence.entries[0];
    config.display.views.date.mode = ViewMode::Manual;
    expect("Repeated view identifiers and absent manual view", valid());

    reset();
    config.display.views.date.mode = ViewMode::Off;
    sequence.entries[1].durationMs = 0;
    expect("Off view retains its entry and duration", valid());
    config.display.views.setModes({ViewMode::Off, ViewMode::Off, ViewMode::Off,
                                   ViewMode::Off, ViewMode::Off});
    expect("Reject all views off", invalid("display.views", ValidationErrorCode::ConflictingValues));

    reset();
    config.display.views.setModes({ViewMode::Auto, ViewMode::Manual, ViewMode::Manual,
                                   ViewMode::Manual, ViewMode::Manual});
    sequence.entryCount = 1;
    expect("Single-entry sequence", valid());
    std::memset(sequence.entries[1].id, 'X', sizeof(sequence.entries[1].id));
    expect("Unused entries ignored", valid());

    sequence.entryCount = ConfigurationLimits::MaxDisplaySequenceEntries;
    for (auto& entry : sequence.entries)
        entry = sequence.entries[0];
    expect("Maximum sequence capacity", valid());

    // Test 17: Multiple simultaneous errors.

    reset();

    sequence.entries[0].id[0] = '\0';
    config.display.manualViewTimeoutMs = 0;

    expect(
        "Multiple simultaneous errors",
        !valid() &&
        result.errorCount() == 3 &&
        result.totalErrorCount() == 3 &&
        hasError(
            "display.sequence[0].id",
            ValidationErrorCode::RequiredValueMissing
        ) &&
        hasError(
            "display.manualViewTimeoutMs",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 18: Restore default sequence.

    reset();

    expect(
        "Restored sequence",
        valid() && result.errorCount() == 0
    );
}

void testViewsConfigurationValidation(ApplicationConfig& config, ValidationResult& result)
{

    Serial.println(
        "[CONFIG TEST] Individual view validation"
    );

    auto expect = [](const char* name, bool passed)
    {
        if (!record(passed))
        {
            Serial.printf("[CONFIG TEST] FAIL: %s\r\n", name);
        }
    };

    auto reset = [&]()
    {
        ConfigurationDefaults::apply(
            config,
            ConfigurationProfile::Production
        );
    };

    auto hasError = [&](const char* path,
                        ValidationErrorCode code)
    {
        for (size_t i = 0;
             i < result.errorCount();
             ++i)
        {
            const auto* error = result.getError(i);

            if (error != nullptr &&
                error->code == code &&
                std::strcmp(error->path, path) == 0)
            {
                return true;
            }
        }

        return false;
    };

    auto valid = [&]()
    {
        return ConfigurationValidator::validate(
            config,
            result
        );
    };

    auto invalid = [&](const char* path,
                       ValidationErrorCode code)
    {
        return !valid() && hasError(path, code);
    };

    auto& views = config.display.views;

    // Test 1: Factory defaults.

    reset();

    expect("Default view configuration", valid());

    // Test 2: Alternative time format.

    reset();

    views.time.use24HourFormat = false;
    views.time.blinkColon = false;

    expect("Alternative time format", valid());

    // Test 3: Alternative date format.

    reset();

    views.date.format = DateFormat::MonthDay;

    expect("Alternative date format", valid());

    // Test 4: Invalid date format.

    reset();

    views.date.format =
        static_cast<DateFormat>(255);

    expect(
        "Invalid date format",
        invalid(
            "display.views.date.format",
            ValidationErrorCode::InvalidEnumValue
        )
    );

    // Test 5: Fahrenheit temperature.

    reset();

    views.indoor.unit = TemperatureUnit::Fahrenheit;
    views.outdoor.unit = TemperatureUnit::Fahrenheit;

    expect("Fahrenheit temperature", valid());

    // Test 6: Invalid indoor temperature unit.

    reset();

    views.indoor.unit =
        static_cast<TemperatureUnit>(255);

    expect(
        "Invalid indoor temperature unit",
        invalid(
            "display.views.indoor.unit",
            ValidationErrorCode::InvalidEnumValue
        )
    );

    // Test 7: Invalid outdoor temperature unit.

    reset();

    views.outdoor.unit =
        static_cast<TemperatureUnit>(255);

    expect(
        "Invalid outdoor temperature unit",
        invalid(
            "display.views.outdoor.unit",
            ValidationErrorCode::InvalidEnumValue
        )
    );

    // Test 8: Temperature icons disabled.

    reset();

    views.indoor.showIcon = false;
    views.outdoor.showIcon = false;

    expect("Temperature icons disabled", valid());

    // Test 9: Black colour.

    reset();

    views.time.appearance.foregroundColor = MatrixColors::Black;

    expect("Black colour permitted", valid());

    // Test 10: Maximum RGBW colour.

    reset();

    views.time.appearance.foregroundColor = MatrixColor(
        255, 255, 255, 255
    );

    expect("Maximum RGBW colour", valid());

    // Test 11: Empty scrolling text.

    reset();

    views.scrolling.text[0] = '\0';

    expect(
        "Empty scrolling text",
        invalid(
            "display.views.scrolling.text",
            ValidationErrorCode::RequiredValueMissing
        )
    );

    // Test 12: Unterminated scrolling text.

    reset();

    std::memset(
        views.scrolling.text,
        'X',
        sizeof(views.scrolling.text)
    );

    expect(
        "Unterminated scrolling text",
        invalid(
            "display.views.scrolling.text",
            ValidationErrorCode::InvalidString
        )
    );

    // Test 13: Maximum text length.

    reset();

    std::memset(
        views.scrolling.text,
        'X',
        sizeof(views.scrolling.text) - 1
    );

    views.scrolling.text[
        sizeof(views.scrolling.text) - 1
    ] = '\0';

    expect("Maximum text length", valid());

    // Test 14: Valid two-byte UTF-8.

    reset();

    std::strcpy(
        views.scrolling.text,
        "Z\xC3\xBC" "rich 23\xC2\xB0"
    );

    expect("Valid two-byte UTF-8", valid());

    // Test 15: Valid three-byte UTF-8.

    reset();

    std::strcpy(
        views.scrolling.text,
        "\xE2\x82\xAC"
    );

    expect("Valid three-byte UTF-8", valid());

    // Test 16: Valid four-byte UTF-8.

    reset();

    std::strcpy(
        views.scrolling.text,
        "\xF0\x9F\x98\x80"
    );

    expect("Valid four-byte UTF-8", valid());

    // Test 17: Invalid continuation byte.

    reset();

    std::strcpy(
        views.scrolling.text,
        "\xC3" "X"
    );

    expect(
        "Invalid UTF-8 continuation",
        invalid(
            "display.views.scrolling.text",
            ValidationErrorCode::InvalidString
        )
    );

    // Test 18: Truncated UTF-8 sequence.

    reset();

    std::strcpy(
        views.scrolling.text,
        "\xE2\x82"
    );

    expect(
        "Truncated UTF-8 sequence",
        invalid(
            "display.views.scrolling.text",
            ValidationErrorCode::InvalidString
        )
    );

    // Test 19: Overlong UTF-8 encoding.

    reset();

    std::strcpy(
        views.scrolling.text,
        "\xC0\xAF"
    );

    expect(
        "Overlong UTF-8 encoding",
        invalid(
            "display.views.scrolling.text",
            ValidationErrorCode::InvalidString
        )
    );

    // Test 20: Unicode surrogate code point.

    reset();

    std::strcpy(
        views.scrolling.text,
        "\xED\xA0\x80"
    );

    expect(
        "Unicode surrogate code point",
        invalid(
            "display.views.scrolling.text",
            ValidationErrorCode::InvalidString
        )
    );

    // Test 21: Code point outside Unicode range.

    reset();

    std::strcpy(
        views.scrolling.text,
        "\xF4\x90\x80\x80"
    );

    expect(
        "Invalid Unicode code point",
        invalid(
            "display.views.scrolling.text",
            ValidationErrorCode::InvalidString
        )
    );

    // Test 22: Zero scrolling speed.

    reset();

    views.scrolling.appearance.presentation.scrollSpeed = 0;

    expect(
        "Zero scrolling speed",
        invalid(
            "display.views.scrolling.scrollSpeed",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 23: Minimum scrolling speed.

    reset();

    views.scrolling.appearance.presentation.scrollSpeed = 1;

    expect("Minimum scrolling speed", valid());

    // Test 24: Multiple simultaneous errors.

    reset();

    views.date.format =
        static_cast<DateFormat>(255);

    views.indoor.unit =
        static_cast<TemperatureUnit>(255);

    views.scrolling.appearance.presentation.scrollSpeed = 0;

    expect(
        "Multiple simultaneous errors",
        !valid() &&
        result.errorCount() == 3 &&
        result.totalErrorCount() == 3
    );

    // Test 25: Restore configuration.

    reset();

    expect(
        "Restored view configuration",
        valid() && result.errorCount() == 0
    );
}

#endif

void testCrossConfigurationValidation(
    const ViewRegistry& registry, ApplicationConfig& config, ValidationResult& result
)
{

    Serial.println(
        "[CONFIG TEST] Cross-configuration validation"
    );

    auto expect = [](const char* name, bool passed)
    {
        if (!record(passed))
        {
            Serial.printf("[CONFIG TEST] FAIL: %s\r\n", name);
        }
    };

    auto reset = [&]()
    {
        ConfigurationDefaults::apply(
            config,
            ConfigurationProfile::Production
        );
    };

    auto hasError = [&](const char* path,
                        ValidationErrorCode code)
    {
        for (size_t i = 0;
             i < result.errorCount();
             ++i)
        {
            const auto* error = result.getError(i);

            if (error != nullptr &&
                error->code == code &&
                std::strcmp(error->path, path) == 0)
            {
                return true;
            }
        }

        return false;
    };

    auto valid = [&]()
    {
        return ConfigurationValidator::validate(
            config,
            registry,
            result
        );
    };

    auto invalid = [&](const char* path,
                       ValidationErrorCode code)
    {
        return !valid() && hasError(path, code);
    };

    auto& sequence = config.display.sequence;

    // Test 1: Production defaults.

    reset();

    expect("Production defaults", valid());

    // Test 2: Wokwi defaults.

    ConfigurationDefaults::apply(
        config,
        ConfigurationProfile::Wokwi
    );

    expect("Wokwi defaults", valid());

    // Test 3: Unknown view identifier.

    reset();

    std::strcpy(
        sequence.entries[0].id,
        "unknown"
    );

    expect(
        "Unknown view identifier",
        invalid(
            "display.sequence[0].id",
            ValidationErrorCode::UnknownReference
        )
    );

    // Test 4: Unknown disabled view.

    reset();

    config.display.views.date.mode = ViewMode::Off;

    std::strcpy(
        sequence.entries[1].id,
        "unknown"
    );

    expect(
        "Unknown disabled view",
        invalid(
            "display.sequence[1].id",
            ValidationErrorCode::UnknownReference
        )
    );

    // Test 5: Repeated registered view.

    reset();

    std::strcpy(
        sequence.entries[1].id,
        sequence.entries[0].id
    );

    config.display.views.date.mode = ViewMode::Manual;
    expect("Repeated registered view", valid());

    // Test 6: Case-sensitive identifier.

    reset();

    std::strcpy(
        sequence.entries[0].id,
        "TIME"
    );

    expect(
        "Case-sensitive view identifier",
        invalid(
            "display.sequence[0].id",
            ValidationErrorCode::UnknownReference
        )
    );

    // Test 7: Empty identifier reported once.

    reset();

    sequence.entries[0].id[0] = '\0';

    expect(
        "Empty identifier reported once",
        !valid() &&
        result.totalErrorCount() == 1 &&
        hasError(
            "display.sequence[0].id",
            ValidationErrorCode::RequiredValueMissing
        )
    );

    // Test 8: Unterminated identifier reported once.

    reset();

    std::memset(
        sequence.entries[0].id,
        'X',
        sizeof(sequence.entries[0].id)
    );

    expect(
        "Unterminated identifier reported once",
        !valid() &&
        result.totalErrorCount() == 1 &&
        hasError(
            "display.sequence[0].id",
            ValidationErrorCode::InvalidString
        )
    );

    // Test 9: Invalid array count.

    reset();

    sequence.entryCount = 255;

    expect(
        "Invalid array count",
        !valid() &&
        result.totalErrorCount() == 1 &&
        hasError(
            "display.sequence",
            ValidationErrorCode::InvalidArrayCount
        )
    );

    // Test 10: Structural validation without registry.

    reset();

    std::strcpy(
        sequence.entries[0].id,
        "unknown"
    );

    expect(
        "Structural validation without registry",
        ConfigurationValidator::validate(
            config,
            result
        )
    );

    // Test 11: Combined structural and reference errors.

    reset();

    config.device.name[0] = '\0';

    std::strcpy(
        sequence.entries[0].id,
        "unknown"
    );

    expect(
        "Combined validation errors",
        !valid() &&
        result.totalErrorCount() == 2 &&
        hasError(
            "device.name",
            ValidationErrorCode::RequiredValueMissing
        ) &&
        hasError(
            "display.sequence[0].id",
            ValidationErrorCode::UnknownReference
        )
    );

    // Test 12: Automatic brightness without sensor.

    reset();

    config.sensors.ambientLight.enabled = false;

    config.display.brightness.mode =
        BrightnessMode::Automatic;

    expect(
        "Automatic brightness without sensor",
        valid()
    );

    // Test 13: Manual brightness with sensor.

    reset();

    config.sensors.ambientLight.enabled = true;

    config.display.brightness.mode =
        BrightnessMode::Manual;

    expect(
        "Manual brightness with sensor",
        valid()
    );

    // Test 14: Presence management without sensor.

    reset();

    config.services.presence.enabled = false;
    config.display.presence.enabled = true;

    expect(
        "Presence management without sensor",
        valid()
    );

    // Test 15: Presence sensor without management.

    reset();

    config.services.presence.enabled = true;
    config.display.presence.enabled = false;

    expect(
        "Presence sensor without management",
        valid()
    );

    // Test 16: Wi-Fi disabled with NTP configured.

    reset();

    config.services.wifi.enabled = false;

    expect(
        "Wi-Fi disabled with NTP configured",
        valid()
    );

    // Test 17: Reference error capacity.

    reset();

    sequence.entryCount =
        ConfigurationLimits::MaxDisplaySequenceEntries;

    for (size_t i = 0;
         i < sequence.entryCount;
         ++i)
    {
        sequence.entries[i] = sequence.entries[0];

        std::strcpy(
            sequence.entries[i].id,
            "unknown"
        );
    }

    expect(
        "Reference error capacity",
        !valid() &&
        result.errorCount() ==
            ValidationResult::capacity() &&
        result.totalErrorCount() ==
            sequence.entryCount + NormalViewCount &&
        result.isTruncated()
    );

    // Test 18: Restore valid configuration.

    reset();

    expect(
        "Restored configuration",
        valid() &&
        result.errorCount() == 0 &&
        !result.isTruncated()
    );
}

void testConfigurationManager(
    const ViewRegistry& registry, ApplicationConfig& snapshot, ValidationResult& result, ConfigurationManager& manager, ConfigurationManager& wokwiManager
)
{

    uint32_t revision = 0;

    Serial.println(
        "[CONFIG MANAGER TEST] Core functionality"
    );

    auto expect = [](const char* name, bool passed)
    {
        if (!record(passed))
        {
            Serial.printf("[CONFIG MANAGER TEST] FAIL: %s\r\n", name);
        }
    };

    // Test 1: Initial state.

    expect(
        "Initial state",
        !manager.isInitialized() &&
        manager.getRevision() == 0
    );

    // Test 2: Snapshot before initialization.

    snapshot.schemaVersion = 99;
    revision = 99;

    expect(
        "Snapshot before initialization",
        !manager.getSnapshot(snapshot, revision) &&
        snapshot.schemaVersion == 99 &&
        revision == 99
    );

    // Test 3: Invalid configuration profile.

    expect(
        "Invalid configuration profile",
        !manager.begin(
            static_cast<ConfigurationProfile>(255),
            registry,
            result
        ) &&
        !manager.isInitialized() &&
        manager.getRevision() == 0 &&
        !result.isValid()
    );

    // Test 4: Initialization with empty registry.

    ViewRegistry emptyRegistry;

    expect(
        "Initialization with empty registry",
        !manager.begin(
            ConfigurationProfile::Production,
            emptyRegistry,
            result
        ) &&
        !manager.isInitialized() &&
        manager.getRevision() == 0 &&
        !result.isValid()
    );

    // Test 5: Successful initialization after failure.

    expect(
        "Production initialization",
        manager.begin(
            ConfigurationProfile::Production,
            registry,
            result
        ) &&
        manager.isInitialized() &&
        manager.getRevision() == 1 &&
        result.isValid()
    );

    // Test 6: Obtain configuration snapshot.

    expect(
        "Configuration snapshot",
        manager.getSnapshot(snapshot, revision) &&
        revision == 1 &&
        snapshot.schemaVersion ==
            ConfigurationLimits::SchemaVersion
    );

    // Test 7: Production defaults.

    expect(
        "Production defaults",
        !snapshot.services.wifi.enabled &&
        snapshot.display.brightness.manualPercent == 25 &&
        snapshot.display.brightness.fallbackBrightnessPercent == 20
    );

    // Test 8: Snapshot independence.

    snapshot.device.name[0] = '\0';
    snapshot.display.brightness.manualPercent = 10;
    snapshot.display.sequence.entryCount = 0;

    expect(
        "Snapshot independence",
        manager.getSnapshot(snapshot, revision) &&
        snapshot.device.name[0] != '\0' &&
        snapshot.display.brightness.manualPercent == 25 &&
        snapshot.display.sequence.entryCount == 5 &&
        revision == 1
    );

    // Test 9: Repeated initialization rejected.

    expect(
        "Repeated initialization rejected",
        !manager.begin(
            ConfigurationProfile::Wokwi,
            registry,
            result
        ) &&
        manager.isInitialized() &&
        manager.getRevision() == 1 &&
        !result.isValid()
    );

    // Test 10: Active configuration preserved.

    expect(
        "Active configuration preserved",
        manager.getSnapshot(snapshot, revision) &&
        !snapshot.services.wifi.enabled &&
        snapshot.display.brightness.manualPercent == 25 &&
        revision == 1
    );

    // Test 11: Wokwi initialization.

    expect(
        "Wokwi initialization",
        wokwiManager.begin(
            ConfigurationProfile::Wokwi,
            registry,
            result
        ) &&
        wokwiManager.isInitialized() &&
        wokwiManager.getRevision() == 1 &&
        result.isValid()
    );

    // Test 12: Wokwi defaults.

    expect(
        "Wokwi defaults",
        wokwiManager.getSnapshot(snapshot, revision) &&
        snapshot.services.wifi.enabled &&
        std::strcmp(
            snapshot.services.wifi.ssid,
            "Wokwi-GUEST"
        ) == 0 &&
        snapshot.services.wifi.channel == 6 &&
        snapshot.display.brightness.manualPercent == 100 &&
        snapshot.display.brightness.fallbackBrightnessPercent == 20 &&
        revision == 1
    );

    // Test 13: Independent manager instances.

    expect(
        "Independent manager instances",
        manager.getSnapshot(snapshot, revision) &&
        !snapshot.services.wifi.enabled &&
        snapshot.display.brightness.manualPercent == 25 &&
        revision == 1
    );

    // Memory diagnostics.

    Serial.printf(
        "[CONFIG MANAGER TEST] ApplicationConfig: %u bytes\r\n",
        static_cast<unsigned>(
            sizeof(ApplicationConfig)
        )
    );

    Serial.printf(
        "[CONFIG MANAGER TEST] ConfigurationManager: %u bytes\r\n",
        static_cast<unsigned>(
            sizeof(ConfigurationManager)
        )
    );

    Serial.printf(
        "[CONFIG MANAGER TEST] Free heap: %u bytes\r\n",
        static_cast<unsigned>(
            ESP.getFreeHeap()
        )
    );
}

void testConfigurationTransactions(
    const ViewRegistry& registry, ApplicationConfig& candidate, ApplicationConfig& snapshot, ValidationResult& result, ConfigurationManager& manager
)
{

    uint32_t revision = 0;

    using UpdateResult = ConfigurationUpdateResult;

    Serial.println(
        "[CONFIG MANAGER TEST] Configuration transactions"
    );

    auto expect = [](const char* name, bool passed)
    {
        if (!record(passed))
        {
            Serial.printf("[CONFIG MANAGER TEST] FAIL: %s\r\n", name);
        }
    };

    auto submit = [&](uint32_t expectedRevision)
    {
        return manager.replaceConfiguration(
            candidate,
            expectedRevision,
            registry,
            result
        );
    };

    // Test 1: Replacement before initialization.

    expect(
        "Replacement before initialization",
        submit(0) == UpdateResult::NotInitialized &&
        manager.getRevision() == 0 &&
        result.isValid()
    );

    // Test 2: Initialize manager.

    const bool initialized = manager.begin(
        ConfigurationProfile::Production,
        registry,
        result
    );

    expect(
        "Transaction manager initialization",
        initialized &&
        manager.getRevision() == 1
    );

    if (!initialized)
    {
        return;
    }

    // Test 3: Obtain candidate snapshot.

    expect(
        "Candidate snapshot",
        manager.getSnapshot(candidate, revision) &&
        revision == 1
    );

    // Test 4: Successful replacement.

    candidate.display.brightness.manualPercent = 100;

    expect(
        "Successful replacement",
        submit(revision) == UpdateResult::Success &&
        manager.getRevision() == 2 &&
        result.isValid()
    );

    // Test 5: Committed configuration.

    expect(
        "Committed configuration",
        manager.getSnapshot(snapshot, revision) &&
        snapshot.display.brightness.manualPercent == 100 &&
        revision == 2
    );

    // Test 6: Candidate independence.

    candidate.display.brightness.manualPercent = 60;

    expect(
        "Candidate independence",
        manager.getSnapshot(snapshot, revision) &&
        snapshot.display.brightness.manualPercent == 100 &&
        revision == 2
    );

    // Test 7: Stale revision.

    expect(
        "Stale revision rejected",
        submit(1) == UpdateResult::RevisionConflict &&
        manager.getRevision() == 2 &&
        result.isValid()
    );

    // Test 8: Future revision.

    expect(
        "Future revision rejected",
        submit(3) == UpdateResult::RevisionConflict &&
        manager.getRevision() == 2
    );

    // Test 9: Revision zero.

    expect(
        "Revision zero rejected",
        submit(0) == UpdateResult::RevisionConflict &&
        manager.getRevision() == 2
    );

    // Test 10: Configuration preserved after conflict.

    expect(
        "Configuration preserved after conflict",
        manager.getSnapshot(snapshot, revision) &&
        snapshot.display.brightness.manualPercent == 100 &&
        revision == 2
    );

    // Test 11: Invalid candidate.

    candidate = snapshot;
    candidate.display.brightness.manualPercent = 0;

    expect(
        "Invalid candidate rejected",
        submit(revision) == UpdateResult::ValidationFailed &&
        !result.isValid() &&
        manager.getRevision() == 2
    );

    // Test 12: Validation error details.

    const auto* error = result.getError(0);

    expect(
        "Validation error details",
        result.errorCount() == 1 &&
        error != nullptr &&
        error->code ==
            ValidationErrorCode::ValueOutOfRange &&
        std::strcmp(
            error->path,
            "display.brightness.manualPercent"
        ) == 0
    );

    // Test 13: Configuration preserved after validation failure.

    expect(
        "Configuration preserved after validation failure",
        manager.getSnapshot(snapshot, revision) &&
        snapshot.display.brightness.manualPercent == 100 &&
        revision == 2
    );

    // Test 14: Unknown view reference.

    candidate = snapshot;

    std::strcpy(
        candidate.display.sequence.entries[0].id,
        "unknown"
    );

    expect(
        "Unknown view reference rejected",
        submit(revision) == UpdateResult::ValidationFailed &&
        !result.isValid() &&
        manager.getRevision() == 2
    );

    // Test 15: Reference validation error details.

    error = result.getError(0);

    expect(
        "Reference validation error details",
        result.errorCount() == 1 &&
        error != nullptr &&
        error->code ==
            ValidationErrorCode::UnknownReference &&
        std::strcmp(
            error->path,
            "display.sequence[0].id"
        ) == 0
    );

    // Test 16: Previous validation errors cleared.

    expect(
        "Previous validation errors cleared",
        submit(1) == UpdateResult::RevisionConflict &&
        result.isValid() &&
        result.errorCount() == 0
    );

    // Test 17: Successful retry with corrected candidate.

    candidate = snapshot;

    candidate.display.brightness.manualPercent = 60;

    expect(
        "Corrected candidate accepted",
        submit(revision) == UpdateResult::Success &&
        manager.getRevision() == 3 &&
        result.isValid()
    );

    // Test 18: Multi-section transaction.

    const bool snapshotObtained =
        manager.getSnapshot(candidate, revision);

    std::strcpy(
        candidate.device.name,
        "Kitchen Clock"
    );

    candidate.display.brightness.manualPercent = 80;
    candidate.display.sequence.entries[0].durationMs = 15000;
    candidate.display.views.time.blinkColon = false;

    expect(
        "Multi-section transaction",
        snapshotObtained &&
        submit(revision) == UpdateResult::Success &&
        manager.getRevision() == 4
    );

    // Test 19: All sections committed.

    expect(
        "All sections committed",
        manager.getSnapshot(snapshot, revision) &&
        std::strcmp(
            snapshot.device.name,
            "Kitchen Clock"
        ) == 0 &&
        snapshot.display.brightness.manualPercent == 80 &&
        snapshot.display.sequence.entries[0].durationMs ==
            15000 &&
        !snapshot.display.views.time.blinkColon &&
        revision == 4
    );

    // Test 20: Invalid multi-section transaction.

    candidate = snapshot;

    std::strcpy(
        candidate.device.name,
        "Invalid Clock"
    );

    candidate.display.brightness.manualPercent = 86;
    candidate.display.manualViewTimeoutMs = 0;

    expect(
        "Invalid multi-section transaction",
        submit(revision) == UpdateResult::ValidationFailed &&
        manager.getRevision() == 4
    );

    // Test 21: No partial commit.

    expect(
        "No partial commit",
        manager.getSnapshot(snapshot, revision) &&
        std::strcmp(
            snapshot.device.name,
            "Kitchen Clock"
        ) == 0 &&
        snapshot.display.brightness.manualPercent == 80 &&
        snapshot.display.sequence.entries[0].durationMs ==
            15000 &&
        !snapshot.display.views.time.blinkColon &&
        revision == 4
    );

    // Test 22: Identical configuration replacement.

    candidate = snapshot;

    expect(
        "Identical configuration replacement",
        submit(revision) == UpdateResult::Success &&
        manager.getRevision() == 5 &&
        result.isValid()
    );

    // Test 23: Restore factory defaults.

    ConfigurationDefaults::apply(
        candidate,
        ConfigurationProfile::Production
    );

    expect(
        "Restore factory defaults",
        submit(5) == UpdateResult::Success &&
        manager.getRevision() == 6
    );

    // Test 24: Final configuration verification.

    expect(
        "Final configuration verification",
        manager.getSnapshot(snapshot, revision) &&
        std::strcmp(
            snapshot.device.name,
            "Matrix Clock"
        ) == 0 &&
        snapshot.display.brightness.manualPercent == 25 &&
        snapshot.display.sequence.entries[0].durationMs ==
            10000 &&
        snapshot.display.views.time.blinkColon &&
        revision == 6 &&
        result.isValid()
    );

    Serial.printf(
        "[CONFIG MANAGER TEST] Final revision: %u\r\n",
        static_cast<unsigned>(manager.getRevision())
    );

    Serial.printf(
        "[CONFIG MANAGER TEST] Free heap: %u bytes\r\n",
        static_cast<unsigned>(ESP.getFreeHeap())
    );
}

void testDefaults(ApplicationConfig& applicationConfig)
{

    #ifdef WOKWI_SIMULATION

    constexpr ConfigurationProfile profile =
        ConfigurationProfile::Wokwi;

    #else

    constexpr ConfigurationProfile profile =
        ConfigurationProfile::Production;

    #endif

    ConfigurationDefaults::apply(
        applicationConfig,
        profile
    );


    // Deliberately modify several configuration sections.

    applicationConfig.schemaVersion = 99;

    applicationConfig.device.name[0] = '\0';

    applicationConfig.services.wifi.enabled = false;

    applicationConfig.services.wifi.ssid[0] = '\0';

    applicationConfig.display.brightness.manualPercent = 10;

    applicationConfig.display.sequence.entryCount = 0;

    applicationConfig.display.views.time.blinkColon = false;

    applicationConfig.display.views.scrolling.text[0] = '\0';

    // Restore factory defaults.

    ConfigurationDefaults::apply(
        applicationConfig,
        profile
    );
}
}

Diagnostics::Result ConfigurationTest::run(const ViewRegistry& registry)
{
    passedCount = failedCount = 0;
#if DIAGNOSTICS_LEVEL >= 2
    const auto heapBefore = ESP.getFreeHeap();
#endif
    {
        struct Fixture
        {
            ApplicationConfig config{};
            ApplicationConfig snapshot{};
            ValidationResult result;
        };
        std::unique_ptr<Fixture> fixture(new (std::nothrow) Fixture);
        if (!fixture)
        {
            Serial.println("[CONFIG TEST] Fixture allocation failed");
            return Diagnostics::Result::Incomplete;
        }
        auto& config = fixture->config;
        auto& result = fixture->result;
        auto& snapshot = fixture->snapshot;
        testDefaults(config);
        testConfigurationValidation(config, result);
#if DIAGNOSTICS_LEVEL >= 2
        testServiceConfigurationValidation(config, result);
        testDisplayBrightnessValidation(config, result);
        testDisplaySequenceValidation(config, result);
        testViewsConfigurationValidation(config, result);
#endif

        testCrossConfigurationValidation(registry, config, result);
        {
            std::unique_ptr<ConfigurationManager> manager(new (std::nothrow) ConfigurationManager);
            std::unique_ptr<ConfigurationManager> wokwiManager(new (std::nothrow) ConfigurationManager);
            if (!manager || !wokwiManager)
            {
                Serial.println("[CONFIG TEST] Manager allocation failed");
                return Diagnostics::Result::Incomplete;
            }
            testConfigurationManager(registry, snapshot, result, *manager, *wokwiManager);
        }
        {
            std::unique_ptr<ConfigurationManager> manager(new (std::nothrow) ConfigurationManager);
            if (!manager)
            {
                Serial.println("[CONFIG TEST] Transaction manager allocation failed");
                return Diagnostics::Result::Incomplete;
            }
            ConfigurationDefaults::apply(config, ConfigurationProfile::Production);
            testConfigurationTransactions(registry, config, snapshot, result, *manager);
        }
    }
#if DIAGNOSTICS_LEVEL >= 2
    Serial.printf("[CONFIG TEST] Heap before: %u, after: %u bytes\r\n", static_cast<unsigned>(heapBefore), static_cast<unsigned>(ESP.getFreeHeap()));
    if (passedCount + failedCount != 145)
    {
        Serial.printf("[CONFIG TEST] Expected 145 assertions, ran %u\r\n", passedCount + failedCount);
        return Diagnostics::Result::Incomplete;
    }
#endif
    return failedCount == 0 ? Diagnostics::Result::Passed : Diagnostics::Result::Failed;
}
#endif
