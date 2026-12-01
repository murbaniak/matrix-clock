#include "ConfigurationTest.h"

#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS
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

    Serial.printf(
        "[CONFIG TEST] Valid schema: %s\r\n",
        record(valid && result.errorCount() == 0)
            ? "PASS" : "FAIL"
    );

    // Test 2: Invalid schema version.

    const uint16_t originalVersion =
        config.schemaVersion;

    config.schemaVersion = 99;

    valid = ConfigurationValidator::validate(
        config,
        result
    );

    Serial.printf(
        "[CONFIG TEST] Invalid schema: %s\r\n",
        record(!valid && result.errorCount() == 1)
            ? "PASS" : "FAIL"
    );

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

    Serial.printf(
        "[CONFIG TEST] Restored schema: %s\r\n",
        record(valid && result.errorCount() == 0)
            ? "PASS" : "FAIL"
    );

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

    Serial.printf(
        "[CONFIG TEST] Error capacity: %s\r\n",
        record(result.errorCount() == 16 &&
        result.totalErrorCount() == 20 &&
        result.isTruncated() &&
        !result.isValid())
            ? "PASS" : "FAIL"
    );

    // Test 5: Out-of-range access.

    Serial.printf(
        "[CONFIG TEST] Out-of-range access: %s\r\n",
        record(result.getError(result.errorCount()) == nullptr)
            ? "PASS" : "FAIL"
    );

    // Test 6: Clear validation result.

    result.clear();

    Serial.printf(
        "[CONFIG TEST] Clear result: %s\r\n",
        record(result.isValid() &&
        result.errorCount() == 0 &&
        result.totalErrorCount() == 0 &&
        !result.isTruncated() &&
        result.getError(0) == nullptr)
            ? "PASS" : "FAIL"
    );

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

void testServiceConfigurationValidation(ApplicationConfig& config, ValidationResult& result)
{

    Serial.println(
        "[CONFIG TEST] Device and service validation"
    );

    auto expect = [](const char* name, bool passed)
    {
        Serial.printf(
            "[CONFIG TEST] %s: %s\r\n",
            name,
            record(passed) ? "PASS" : "FAIL"
        );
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

    // Test 12: Ambient light smoothing disabled.

    reset();

    config.services.ambientLight.smoothingTimeMs = 0;

    expect(
        "Ambient light smoothing disabled",
        ConfigurationValidator::validate(config, result)
    );

    // Test 13: Invalid ambient light timeout.

    reset();

    config.services.ambientLight.unavailableTimeoutMs =
        config.services.ambientLight.pollIntervalMs;

    expect(
        "Invalid ambient light timeout",
        !ConfigurationValidator::validate(config, result) &&
        hasError(
            "services.ambientLight.unavailableTimeoutMs",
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
        Serial.printf(
            "[CONFIG TEST] %s: %s\r\n",
            name,
            record(passed) ? "PASS" : "FAIL"
        );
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

    // Test 3: Inconsistent brightness limits.

    reset();

    brightness.minimumLevel = 200;
    brightness.maximumLevel = 100;

    expect(
        "Inconsistent brightness limits",
        invalid(
            "display.brightness.minimumLevel",
            ValidationErrorCode::ConflictingValues
        )
    );

    // Test 4: Manual brightness outside limits.

    reset();

    brightness.manualLevel = 0;

    expect(
        "Manual brightness outside limits",
        invalid(
            "display.brightness.manualLevel",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 5: Fallback brightness outside limits.

    reset();

    brightness.fallbackLevel = 0;

    expect(
        "Fallback brightness outside limits",
        invalid(
            "display.brightness.fallbackLevel",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 6: Zero brightness permitted.

    reset();

    brightness.minimumLevel = 0;
    brightness.manualLevel = 0;
    brightness.fallbackLevel = 0;

    expect("Zero brightness permitted", valid());

    // Test 7: Immediate brightness transition.

    reset();

    brightness.transitionMs = 0;
    brightness.deadband = 0;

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

    brightness.curve[2].level = 1;

    expect(
        "Decreasing curve brightness",
        invalid(
            "display.brightness.curve[2].level",
            ValidationErrorCode::InvalidOrdering
        )
    );

    // Test 16: Equal brightness levels permitted.

    reset();

    brightness.curve[2].level =
        brightness.curve[1].level;

    expect("Equal curve brightness levels", valid());

    // Test 17: Curve outside brightness limits.

    reset();

    brightness.minimumLevel = 10;
    brightness.maximumLevel = 100;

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
        Serial.printf(
            "[CONFIG TEST] %s: %s\r\n",
            name,
            record(passed) ? "PASS" : "FAIL"
        );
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

    // Test 7: Zero duration.

    reset();

    sequence.entries[2].durationMs = 0;

    expect(
        "Zero duration",
        invalid(
            "display.sequence[2].durationMs",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 8: Minimum positive duration.

    reset();

    sequence.entries[0].durationMs = 1;

    expect("Minimum positive duration", valid());

    // Test 9: Repeated view identifiers.

    reset();

    std::strcpy(
        sequence.entries[1].id,
        sequence.entries[0].id
    );

    expect("Repeated view identifiers", valid());

    // Test 10: Disabled entry.

    reset();

    sequence.entries[1].enabled = false;

    expect("Disabled entry", valid());

    // Test 11: Invalid disabled entry.

    reset();

    sequence.entries[1].enabled = false;
    sequence.entries[1].durationMs = 0;

    expect(
        "Invalid disabled entry",
        invalid(
            "display.sequence[1].durationMs",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 12: All entries disabled.

    reset();

    for (size_t i = 0;
         i < sequence.entryCount;
         ++i)
    {
        sequence.entries[i].enabled = false;
    }

    expect(
        "All entries disabled",
        invalid(
            "display.sequence",
            ValidationErrorCode::ConflictingValues
        )
    );

    // Test 13: Single enabled entry.

    reset();

    for (size_t i = 1;
         i < sequence.entryCount;
         ++i)
    {
        sequence.entries[i].enabled = false;
    }

    expect("Single enabled entry", valid());

    // Test 14: Single-entry sequence.

    reset();

    sequence.entryCount = 1;

    expect("Single-entry sequence", valid());

    // Test 15: Maximum sequence capacity.

    reset();

    sequence.entryCount =
        ConfigurationLimits::MaxDisplaySequenceEntries;

    for (size_t i = 0;
         i < sequence.entryCount;
         ++i)
    {
        sequence.entries[i] = sequence.entries[0];
    }

    expect("Maximum sequence capacity", valid());

    // Test 16: Unused entries ignored.

    reset();

    sequence.entryCount = 1;

    std::memset(
        sequence.entries[1].id,
        'X',
        sizeof(sequence.entries[1].id)
    );

    sequence.entries[1].durationMs = 0;

    expect("Unused entries ignored", valid());

    // Test 17: Multiple simultaneous errors.

    reset();

    sequence.entries[0].id[0] = '\0';
    sequence.entries[1].durationMs = 0;

    expect(
        "Multiple simultaneous errors",
        !valid() &&
        result.errorCount() == 2 &&
        result.totalErrorCount() == 2 &&
        hasError(
            "display.sequence[0].id",
            ValidationErrorCode::RequiredValueMissing
        ) &&
        hasError(
            "display.sequence[1].durationMs",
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
        Serial.printf(
            "[CONFIG TEST] %s: %s\r\n",
            name,
            record(passed) ? "PASS" : "FAIL"
        );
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

    views.time.color = MatrixColors::Black;

    expect("Black colour permitted", valid());

    // Test 10: Maximum RGBW colour.

    reset();

    views.time.color = MatrixColor(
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

    views.scrolling.pixelsPerSecond = 0;

    expect(
        "Zero scrolling speed",
        invalid(
            "display.views.scrolling.pixelsPerSecond",
            ValidationErrorCode::ValueOutOfRange
        )
    );

    // Test 23: Minimum scrolling speed.

    reset();

    views.scrolling.pixelsPerSecond = 1;

    expect("Minimum scrolling speed", valid());

    // Test 24: Multiple simultaneous errors.

    reset();

    views.date.format =
        static_cast<DateFormat>(255);

    views.indoor.unit =
        static_cast<TemperatureUnit>(255);

    views.scrolling.pixelsPerSecond = 0;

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

void testCrossConfigurationValidation(
    const ViewRegistry& registry, ApplicationConfig& config, ValidationResult& result
)
{

    Serial.println(
        "[CONFIG TEST] Cross-configuration validation"
    );

    auto expect = [](const char* name, bool passed)
    {
        Serial.printf(
            "[CONFIG TEST] %s: %s\r\n",
            name,
            record(passed) ? "PASS" : "FAIL"
        );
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

    sequence.entries[1].enabled = false;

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

    config.services.ambientLight.enabled = false;

    config.display.brightness.mode =
        BrightnessMode::Automatic;

    expect(
        "Automatic brightness without sensor",
        valid()
    );

    // Test 13: Manual brightness with sensor.

    reset();

    config.services.ambientLight.enabled = true;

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
            sequence.entryCount &&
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
        Serial.printf(
            "[CONFIG MANAGER TEST] %s: %s\r\n",
            name,
            record(passed) ? "PASS" : "FAIL"
        );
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
        snapshot.display.brightness.manualLevel == 64 &&
        snapshot.display.brightness.fallbackLevel == 64
    );

    // Test 8: Snapshot independence.

    snapshot.device.name[0] = '\0';
    snapshot.display.brightness.manualLevel = 10;
    snapshot.display.sequence.entryCount = 0;

    expect(
        "Snapshot independence",
        manager.getSnapshot(snapshot, revision) &&
        snapshot.device.name[0] != '\0' &&
        snapshot.display.brightness.manualLevel == 64 &&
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
        snapshot.display.brightness.manualLevel == 64 &&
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
        snapshot.display.brightness.manualLevel == 255 &&
        snapshot.display.brightness.fallbackLevel == 255 &&
        revision == 1
    );

    // Test 13: Independent manager instances.

    expect(
        "Independent manager instances",
        manager.getSnapshot(snapshot, revision) &&
        !snapshot.services.wifi.enabled &&
        snapshot.display.brightness.manualLevel == 64 &&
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
        Serial.printf(
            "[CONFIG MANAGER TEST] %s: %s\r\n",
            name,
            record(passed) ? "PASS" : "FAIL"
        );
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

    candidate.display.brightness.manualLevel = 100;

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
        snapshot.display.brightness.manualLevel == 100 &&
        revision == 2
    );

    // Test 6: Candidate independence.

    candidate.display.brightness.manualLevel = 150;

    expect(
        "Candidate independence",
        manager.getSnapshot(snapshot, revision) &&
        snapshot.display.brightness.manualLevel == 100 &&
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
        snapshot.display.brightness.manualLevel == 100 &&
        revision == 2
    );

    // Test 11: Invalid candidate.

    candidate = snapshot;
    candidate.display.brightness.manualLevel = 0;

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
            "display.brightness.manualLevel"
        ) == 0
    );

    // Test 13: Configuration preserved after validation failure.

    expect(
        "Configuration preserved after validation failure",
        manager.getSnapshot(snapshot, revision) &&
        snapshot.display.brightness.manualLevel == 100 &&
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

    candidate.display.brightness.manualLevel = 150;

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

    candidate.display.brightness.manualLevel = 200;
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
        snapshot.display.brightness.manualLevel == 200 &&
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

    candidate.display.brightness.manualLevel = 220;
    candidate.display.sequence.entries[0].durationMs = 0;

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
        snapshot.display.brightness.manualLevel == 200 &&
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
        snapshot.display.brightness.manualLevel == 64 &&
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

    applicationConfig.display.brightness.manualLevel = 10;

    applicationConfig.display.sequence.entryCount = 0;

    applicationConfig.display.views.time.blinkColon = false;

    applicationConfig.display.views.scrolling.text[0] = '\0';

    // Restore factory defaults.

    ConfigurationDefaults::apply(
        applicationConfig,
        profile
    );


    Serial.printf(
        "[CONFIG] Profile: %s\r\n",
        profile == ConfigurationProfile::Wokwi
            ? "Wokwi"
            : "Production"
    );

    Serial.printf(
        "[CONFIG] Wi-Fi enabled: %u\r\n",
        static_cast<unsigned>(
            applicationConfig.services.wifi.enabled)
    );

    Serial.printf(
        "[CONFIG] Wi-Fi SSID: %s\r\n",
        applicationConfig.services.wifi.ssid
    );

    Serial.printf(
        "[CONFIG] Wi-Fi channel: %u\r\n",
        static_cast<unsigned>(
            applicationConfig.services.wifi.channel)
    );

    Serial.printf(
        "[CONFIG] Manual brightness: %u\r\n",
        static_cast<unsigned>(
            applicationConfig.display.brightness.manualLevel)
    );

    Serial.printf(
        "[CONFIG] Fallback brightness: %u\r\n",
        static_cast<unsigned>(
            applicationConfig.display.brightness.fallbackLevel)
    );    

    const auto& deviceConfig = applicationConfig.device;
    const auto& servicesConfig = applicationConfig.services;
    const auto& displayConfig = applicationConfig.display;

    Serial.printf(
        "[CONFIG] Schema version: %u\r\n",
        static_cast<unsigned>(
            applicationConfig.schemaVersion)
    );

    Serial.printf(
        "[CONFIG] Device name: %s\r\n",
        deviceConfig.name
    );

    Serial.printf(
        "[CONFIG] DeviceConfig size: %u bytes\r\n",
        static_cast<unsigned>(sizeof(DeviceConfig))
    );

    Serial.printf(
        "[CONFIG] Ambient light enabled: %u\r\n",
        static_cast<unsigned>(
            servicesConfig.ambientLight.enabled)
    );

    Serial.printf(
        "[CONFIG] Ambient light polling: %lu ms\r\n",
        static_cast<unsigned long>(
            servicesConfig.ambientLight.pollIntervalMs)
    );

    Serial.printf(
        "[CONFIG] Ambient light smoothing: %lu ms\r\n",
        static_cast<unsigned long>(
            servicesConfig.ambientLight.smoothingTimeMs)
    );

    Serial.printf(
        "[CONFIG] Presence enabled: %u\r\n",
        static_cast<unsigned>(
            servicesConfig.presence.enabled)
    );

    Serial.printf(
        "[CONFIG] Sensor absence timeout: %u s\r\n",
        static_cast<unsigned>(
            servicesConfig.presence.sensorAbsenceTimeoutSeconds)
    );

    Serial.printf(
        "[CONFIG] ServicesConfig size: %u bytes\r\n",
        static_cast<unsigned>(sizeof(ServicesConfig))
    );

    const auto& brightness = displayConfig.brightness;
    const auto& presence = displayConfig.presence;

    Serial.printf(
        "[CONFIG] Brightness mode: %s\r\n",
        brightness.mode == BrightnessMode::Automatic
            ? "Automatic"
            : "Manual"
    );

    Serial.printf(
        "[CONFIG] Brightness limits: %u - %u\r\n",
        static_cast<unsigned>(brightness.minimumLevel),
        static_cast<unsigned>(brightness.maximumLevel)
    );

    Serial.printf(
        "[CONFIG] Brightness curve points: %u\r\n",
        static_cast<unsigned>(brightness.curvePointCount)
    );

    for (uint8_t i = 0; i < brightness.curvePointCount; ++i)
    {
        const auto& point = brightness.curve[i];

        Serial.printf(
            "[CONFIG] Curve[%u]: %.1f lux -> %u\r\n",
            static_cast<unsigned>(i),
            static_cast<double>(point.lux),
            static_cast<unsigned>(point.level)
        );
    }

    Serial.printf(
        "[CONFIG] Presence dimming: %lu ms, %u%%\r\n",
        static_cast<unsigned long>(
            presence.dimming.timeoutMs),
        static_cast<unsigned>(
            presence.dimming.brightnessPercent)
    );

    Serial.printf(
        "[CONFIG] Presence switch-off: %lu ms\r\n",
        static_cast<unsigned long>(
            presence.switchOff.timeoutMs)
    );

    Serial.printf(
        "[CONFIG] BrightnessConfig size: %u bytes\r\n",
        static_cast<unsigned>(sizeof(BrightnessConfig))
    );

    Serial.printf(
        "[CONFIG] DisplayPresenceConfig size: %u bytes\r\n",
        static_cast<unsigned>(sizeof(DisplayPresenceConfig))
    );

    Serial.printf(
        "[CONFIG] DisplayConfig size: %u bytes\r\n",
        static_cast<unsigned>(sizeof(DisplayConfig))
    );

    const auto& sequence = displayConfig.sequence;

    Serial.printf(
        "[CONFIG] Display sequence entries: %u\r\n",
        static_cast<unsigned>(sequence.entryCount)
    );

    uint64_t totalDurationMs = 0;

    for (uint8_t i = 0; i < sequence.entryCount; ++i)
    {
        const auto& entry = sequence.entries[i];

        Serial.printf(
            "[CONFIG] Sequence[%u]: %s, enabled=%u, "
            "duration=%lu ms\r\n",
            static_cast<unsigned>(i),
            entry.id,
            static_cast<unsigned>(entry.enabled),
            static_cast<unsigned long>(entry.durationMs)
        );

        if (entry.enabled)
        {
            totalDurationMs += entry.durationMs;
        }
    }

    Serial.printf(
        "[CONFIG] Sequence total duration: %llu ms\r\n",
        static_cast<unsigned long long>(totalDurationMs)
    );

    Serial.printf(
        "[CONFIG] DisplaySequenceEntryConfig size: %u bytes\r\n",
        static_cast<unsigned>(
            sizeof(DisplaySequenceEntryConfig))
    );

    Serial.printf(
        "[CONFIG] DisplaySequenceConfig size: %u bytes\r\n",
        static_cast<unsigned>(
            sizeof(DisplaySequenceConfig))
    );

    const auto& views = displayConfig.views;

    Serial.printf(
        "[CONFIG] Time format: %s\r\n",
        views.time.use24HourFormat ? "24h" : "12h"
    );

    Serial.printf(
        "[CONFIG] Blink colon: %u\r\n",
        static_cast<unsigned>(views.time.blinkColon)
    );

    Serial.printf(
        "[CONFIG] Date format: %s\r\n",
        views.date.format == DateFormat::DayMonth
            ? "DayMonth"
            : "MonthDay"
    );

    Serial.printf(
        "[CONFIG] Indoor temperature color: #%02X%02X%02X%02X\r\n",
        static_cast<unsigned>(views.indoor.color.r),
        static_cast<unsigned>(views.indoor.color.g),
        static_cast<unsigned>(views.indoor.color.b),
        static_cast<unsigned>(views.indoor.color.w)
    );

    Serial.printf(
        "[CONFIG] Outdoor temperature color: #%02X%02X%02X%02X\r\n",
        static_cast<unsigned>(views.outdoor.color.r),
        static_cast<unsigned>(views.outdoor.color.g),
        static_cast<unsigned>(views.outdoor.color.b),
        static_cast<unsigned>(views.outdoor.color.w)
    );

    Serial.printf(
        "[CONFIG] Scrolling text: %s\r\n",
        views.scrolling.text
    );

    Serial.printf(
        "[CONFIG] Scrolling speed: %u pixels/s\r\n",
        static_cast<unsigned>(
            views.scrolling.pixelsPerSecond)
    );

    Serial.printf(
        "[CONFIG] ViewsConfig size: %u bytes\r\n",
        static_cast<unsigned>(sizeof(ViewsConfig))
    );

    Serial.println("[CONFIG] Application configuration summary");

    Serial.printf(
        "[CONFIG] DeviceConfig size: %u bytes\r\n",
        static_cast<unsigned>(sizeof(DeviceConfig))
    );

    Serial.printf(
        "[CONFIG] ServicesConfig size: %u bytes\r\n",
        static_cast<unsigned>(sizeof(ServicesConfig))
    );

    Serial.printf(
        "[CONFIG] DisplayConfig size: %u bytes\r\n",
        static_cast<unsigned>(sizeof(DisplayConfig))
    );

    Serial.printf(
        "[CONFIG] ApplicationConfig size: %u bytes\r\n",
        static_cast<unsigned>(sizeof(ApplicationConfig))
    );

    Serial.printf(
        "[CONFIG] Free heap: %u bytes\r\n",
        static_cast<unsigned>(ESP.getFreeHeap())
    );    

}
}

bool ConfigurationTest::run(const ViewRegistry& registry)
{
    passedCount = failedCount = 0;
    const auto heapBefore = ESP.getFreeHeap();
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
            return false;
        }
        auto& config = fixture->config;
        auto& result = fixture->result;
        auto& snapshot = fixture->snapshot;
        testDefaults(config);
        testConfigurationValidation(config, result);
        testServiceConfigurationValidation(config, result);
        testDisplayBrightnessValidation(config, result);
        testDisplaySequenceValidation(config, result);
        testViewsConfigurationValidation(config, result);
        testCrossConfigurationValidation(registry, config, result);
        {
            std::unique_ptr<ConfigurationManager> manager(new (std::nothrow) ConfigurationManager);
            std::unique_ptr<ConfigurationManager> wokwiManager(new (std::nothrow) ConfigurationManager);
            if (!manager || !wokwiManager)
            {
                Serial.println("[CONFIG TEST] Manager allocation failed");
                return false;
            }
            testConfigurationManager(registry, snapshot, result, *manager, *wokwiManager);
        }
        {
            std::unique_ptr<ConfigurationManager> manager(new (std::nothrow) ConfigurationManager);
            if (!manager)
            {
                Serial.println("[CONFIG TEST] Transaction manager allocation failed");
                return false;
            }
            ConfigurationDefaults::apply(config, ConfigurationProfile::Production);
            testConfigurationTransactions(registry, config, snapshot, result, *manager);
        }
    }
    Serial.printf("[CONFIG TEST] Passed: %u, failed: %u, expected: 145\r\n", passedCount, failedCount);
    Serial.printf("[CONFIG TEST] Heap before: %u, after: %u bytes\r\n", static_cast<unsigned>(heapBefore), static_cast<unsigned>(ESP.getFreeHeap()));
    return passedCount == 145 && failedCount == 0;
}
#endif
