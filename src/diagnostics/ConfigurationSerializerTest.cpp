#include "DiagnosticsConfig.h"


#if DIAGNOSTICS_LEVEL >= 1

#include "LegacyAmbientLightFixture.h"

#include "ConfigurationSerializerTest.h"
#include "ConfigurationColorTest.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <memory>
#include <new>
#include <cstring>
#include <limits>
#include <esp_heap_caps.h>
#include <string.h>

#include "../config/ApplicationConfig.h"
#include "../config/ConfigurationDefaults.h"
#include "../config/ConfigurationSerializer.h"
#include "../config/ConfigurationValidator.h"
#include "../config/ValidationResult.h"
#include "../display/ViewRegistry.h"

namespace
{
    // --------------------------------------------------
    // In-memory JSON stream
    // --------------------------------------------------

    class MemoryStream final : public Stream
    {
    public:
        explicit MemoryStream(size_t capacity = 16384)
        {
            _ready = _buffer.reserve(capacity);

            setTimeout(10);
        }

        bool isReady() const
        {
            return _ready;
        }

        int available() override
        {
            return static_cast<int>(
                _buffer.length() - _position
            );
        }

        int read() override
        {
            if (available() <= 0)
            {
                return -1;
            }

            return static_cast<uint8_t>(
                _buffer[_position++]
            );
        }

        int peek() override
        {
            if (available() <= 0)
            {
                return -1;
            }

            return static_cast<uint8_t>(
                _buffer[_position]
            );
        }

        void flush() override
        {
        }

        size_t write(uint8_t value) override
        {
            if (!_ready)
            {
                return 0;
            }

            return _buffer.concat(
                static_cast<char>(value)
            ) ? 1 : 0;
        }

        size_t write(
            const uint8_t* buffer,
            size_t size) override
        {
            if (!_ready || buffer == nullptr)
            {
                return 0;
            }

            return _buffer.concat(
                reinterpret_cast<const char*>(buffer),
                size
            ) ? size : 0;
        }

        void rewind()
        {
            _position = 0;
        }

        void clear()
        {
            _buffer.remove(0);
            _position = 0;
        }

        const String& content() const
        {
            return _buffer;
        }

        size_t length() const
        {
            return _buffer.length();
        }

    private:
        String _buffer;
        size_t _position = 0;
        bool _ready = false;
    };

    // --------------------------------------------------
    // Test statistics
    // --------------------------------------------------

    struct TestStatistics
    {
        size_t passed = 0;
        size_t failed = 0;
    };

    void check(
        TestStatistics& statistics,
        bool condition,
        const char* description,
        const char* caseName = nullptr)
    {
        if (condition)
        {
            ++statistics.passed;
        }
        else
        {
            ++statistics.failed;

            if (caseName != nullptr)
            {
                Serial.printf("[FAIL] %s: %s\r\n", caseName, description);
            }
            else
            {
                Serial.printf("[FAIL] %s\r\n", description);
            }
        }
    }

    // --------------------------------------------------
    // Validation error reporting
    // --------------------------------------------------

    void printValidationErrors(
        const ValidationResult& result)
    {
        for (size_t i = 0;
             i < result.errorCount();
             ++i)
        {
            const ValidationError* error =
                result.getError(i);

            if (error == nullptr)
            {
                continue;
            }

            Serial.printf(
                "       Error %u: %s - %s\r\n",
                static_cast<unsigned>(error->code),
                error->path,
                error->message
            );
        }

        if (result.isTruncated())
        {
            Serial.println(
                "       Additional errors omitted"
            );
        }
    }

    // --------------------------------------------------
    // Shared temporary test fixture
    // --------------------------------------------------

    struct TestFixture
    {
        ApplicationConfig source{};
        ApplicationConfig restored{};
        ValidationResult validation{};

        MemoryStream originalJson;
        MemoryStream restoredJson;

        bool isReady() const
        {
            return originalJson.isReady() &&
                   restoredJson.isReady();
        }
    };

    // --------------------------------------------------
    // Round-trip test
    // --------------------------------------------------

    void testRoundTrip(
        TestFixture& fixture,
        const ViewRegistry& registry,
        TestStatistics& statistics,
        const char* name,
        bool pretty)
    {
        fixture.originalJson.clear();
        fixture.restoredJson.clear();

        // Validate the source configuration.

        const bool sourceValid =
            ConfigurationValidator::validate(
                fixture.source,
                registry,
                fixture.validation
            );

        check(
            statistics,
            sourceValid,
            "Source configuration is valid",
            name
        );

        if (!sourceValid)
        {
            printValidationErrors(
                fixture.validation
            );

            return;
        }

        // Serialize the source configuration.

        const bool serialized =
            ConfigurationSerializer::serialize(
                fixture.source,
                fixture.originalJson,
                pretty
            );

        check(
            statistics,
            serialized,
            "Source serialization succeeds",
            name
        );

        if (!serialized)
        {
            return;
        }

        check(
            statistics,
            fixture.originalJson.length() > 0,
            "Serialized JSON is not empty",
            name
        );

#if DIAGNOSTICS_LEVEL >= 2
        Serial.printf(
            "       JSON size: %u bytes\r\n",
            static_cast<unsigned>(
                fixture.originalJson.length()
            )
        );
#endif

        // Deliberately modify the destination so that
        // the test cannot succeed without restoring it.

        fixture.restored.schemaVersion = 0;

        strcpy(
            fixture.restored.device.name,
            "UNRESTORED"
        );

        fixture.restored.display.brightness.manualPercent = 0;

        fixture.originalJson.rewind();

        // Deserialize into the destination.

        const bool deserialized =
            ConfigurationSerializer::deserialize(
                fixture.originalJson,
                fixture.restored,
                fixture.validation
            );

        check(
            statistics,
            deserialized,
            "Deserialization succeeds",
            name
        );

        if (!deserialized)
        {
            printValidationErrors(
                fixture.validation
            );

            return;
        }

        check(
            statistics,
            fixture.validation.isValid(),
            "No deserialization errors",
            name
        );

        // Independently validate the restored configuration.

        const bool restoredValid =
            ConfigurationValidator::validate(
                fixture.restored,
                registry,
                fixture.validation
            );

        check(
            statistics,
            restoredValid,
            "Restored configuration is valid",
            name
        );

        if (!restoredValid)
        {
            printValidationErrors(
                fixture.validation
            );

            return;
        }

        // Serialize the restored configuration.

        const bool reserialized =
            ConfigurationSerializer::serialize(
                fixture.restored,
                fixture.restoredJson,
                pretty
            );

        check(
            statistics,
            reserialized,
            "Restored serialization succeeds",
            name
        );

        if (!reserialized)
        {
            return;
        }

        check(
            statistics,
            fixture.originalJson.content() ==
                fixture.restoredJson.content(),
            "Round-trip JSON representations match",
            name
        );
    }

    // --------------------------------------------------
    // Non-default configuration
    // --------------------------------------------------

    void applyCustomConfiguration(
        ApplicationConfig& config)
    {
        // Device

        strcpy(
            config.device.name,
            "Custom Matrix Clock"
        );

        // Wi-Fi

        config.services.wifi.enabled = true;

        config.services.wifi.connectionTimeoutMs = 20000;
        config.services.wifi.reconnectDelayMs = 8000;
        config.services.wifi.pollIntervalMs = 500;

        // Date and time

        strcpy(
            config.services.dateTime.timezone,
            "UTC0"
        );

        strcpy(
            config.services.dateTime.ntpServers[0],
            "time.cloudflare.com"
        );

        strcpy(
            config.services.dateTime.ntpServers[1],
            "time.google.com"
        );

        config.services.dateTime.ntpServers[2][0] = '\0';

        config.services.dateTime.syncIntervalMs = 1800000;

        // Ambient light

        config.sensors.ambientLight.enabled = false;
        config.sensors.ambientLight.sampleIntervalMs = 750;
        config.sensors.ambientLight.failureThreshold = 4;
        config.sensors.ambientLight.staleTimeoutMs = 15000;

        // Presence service

        auto& presence = config.sensors.presence;
        presence.enabled = false;
        presence.retryIntervalMs = 2000;
        presence.staleTimeoutMs = 5000;
        presence.failureThreshold = 4;
        presence.inactiveMode = PresenceInactiveMode::Off;
        presence.inactivityTimeoutMs = 180000;
        presence.dimBrightnessPercent = 30;

        // Display brightness

        auto& brightness = config.display.brightness;

        brightness.mode = BrightnessMode::Manual;
        brightness.manualPercent = 100;
        brightness.automaticCorrectionPercent = 25;
        brightness.minBrightnessPercent = 1;
        brightness.maxBrightnessPercent = 80;
        brightness.fallbackBrightnessPercent = 32;
        brightness.hysteresis.absoluteLevels = 3;
        brightness.filter = {1500, 6200};
        brightness.hysteresis.relativePercent = 7;
        brightness.transitionMs = 750;

        brightness.curvePointCount = 4;

        brightness.curve[0] = {0.0f, 0};
        brightness.curve[1] = {12.5f, 20};
        brightness.curve[2] = {125.25f, 80};
        brightness.curve[3] = {1500.0f, 100};

        // Display sequence, including repeated view IDs.

        auto& sequence = config.display.sequence;

        sequence.entryCount = 6;

        sequence.entries[0] = {"time", 12000};
        sequence.entries[1] = {"date", 5000};
        config.display.views.date.mode = ViewMode::Manual;
        sequence.entries[2] = {"indoor", 6000};
        sequence.entries[3] = {"time", 8000};
        sequence.entries[4] = {"outdoor", 6000};
        sequence.entries[5] = {"text", 15000};

        // Time view

        auto& views = config.display.views;

        views.time.appearance.foregroundColor = MatrixColor(10, 20, 30, 40);
        config.display.use24HourFormat = false;
        views.time.blinkColon = false;

        // Date view

        views.date.appearance.foregroundColor = MatrixColor(50, 60, 70, 80);
        config.display.dateFormat = DateFormat::MonthDay;

        // Indoor temperature view

        views.indoor.appearance.foregroundColor = MatrixColor(90, 100, 110, 120);
        config.display.temperatureUnit = TemperatureUnit::Fahrenheit;
        views.indoor.showIcon = false;

        // Outdoor temperature view

        views.outdoor.appearance.foregroundColor = MatrixColor(130, 140, 150, 160);
        views.outdoor.showIcon = false;

        // Text view, including JSON escaping
        // and a multibyte UTF-8 character.

        strcpy(
            views.text.text,
            "TEST \"CLOCK\" \\ 23\xC2\xB0"
        );

        views.text.appearance.foregroundColor =
            MatrixColor(170, 180, 190, 200);

        views.text.appearance.presentation.scrollSpeed = 25;
    }


    // --------------------------------------------------
    // Fill a bounded string to its maximum capacity
    // --------------------------------------------------

    template <size_t N>
    void fillMaximumString(
        char (&destination)[N],
        char value)
    {
        memset(destination, value, N - 1);

        destination[N - 1] = '\0';
    }

    // --------------------------------------------------
    // Maximum-capacity configuration
    // --------------------------------------------------

    void applyMaximumConfiguration(
        ApplicationConfig& config)
    {
        ConfigurationDefaults::apply(
            config,
            ConfigurationProfile::Production
        );

        fillMaximumString(
            config.device.name,
            'D'
        );

        config.services.wifi.enabled = true;


        config.services.wifi.connectionTimeoutMs =
            std::numeric_limits<uint32_t>::max();

        config.services.wifi.reconnectDelayMs =
            std::numeric_limits<uint32_t>::max();

        fillMaximumString(
            config.services.dateTime.timezone,
            'T'
        );

        for (size_t i = 0;
            i < ConfigurationLimits::MaxNtpServers;
            ++i)
        {
            fillMaximumString(
                config.services.dateTime.ntpServers[i],
                static_cast<char>('A' + i)
            );
        }

        config.services.dateTime.syncIntervalMs =
            std::numeric_limits<uint32_t>::max();

        config.sensors.presence.retryIntervalMs =
            std::numeric_limits<uint32_t>::max();

        auto& brightness = config.display.brightness;

        brightness.minBrightnessPercent = 1;
        brightness.maxBrightnessPercent = 100;
        brightness.manualPercent = 100;
        brightness.fallbackBrightnessPercent = 100;
        brightness.hysteresis.absoluteLevels = 255;

        brightness.transitionMs =
            std::numeric_limits<uint32_t>::max();

        brightness.curvePointCount =
            ConfigurationLimits::MaxBrightnessCurvePoints;

        for (size_t i = 0;
            i < brightness.curvePointCount;
            ++i)
        {
            brightness.curve[i].lux =
                static_cast<float>(i * 100);

            brightness.curve[i].brightnessPercent =
                static_cast<uint8_t>(
                    i * 100 /
                    (brightness.curvePointCount - 1)
                );
        }

        auto& sequence = config.display.sequence;

        config.display.views.setModes({ViewMode::Auto, ViewMode::Manual, ViewMode::Manual,
                                             ViewMode::Manual, ViewMode::Manual});
        sequence.entryCount =
            ConfigurationLimits::MaxDisplaySequenceEntries;

        for (size_t i = 0;
            i < sequence.entryCount;
            ++i)
        {
            strcpy(
                sequence.entries[i].id,
                "time"
            );


            sequence.entries[i].durationMs =
                std::numeric_limits<uint32_t>::max();
        }

        auto& views = config.display.views;

        views.time.appearance.foregroundColor =
            MatrixColor(255, 255, 255, 255);

        views.date.appearance.foregroundColor =
            MatrixColors::Black;

        fillMaximumString(
            views.text.text,
            'X'
        );

        views.text.appearance.presentation.scrollSpeed =
            std::numeric_limits<uint16_t>::max();
    }

    // --------------------------------------------------
    // Prepare a known destination configuration
    // --------------------------------------------------

    void prepareDestination(
        TestFixture& fixture)
    {
        ConfigurationDefaults::apply(
            fixture.restored,
            ConfigurationProfile::Production
        );

        applyCustomConfiguration(
            fixture.restored
        );

        strcpy(
            fixture.restored.device.name,
            "TRANSACTION SENTINEL"
        );
    }

    // --------------------------------------------------
    // Check whether an expected error was reported
    // --------------------------------------------------

    bool containsValidationError(
        const ValidationResult& result,
        ValidationErrorCode expectedCode,
        const char* expectedPath)
    {
        for (size_t i = 0;
            i < result.errorCount();
            ++i)
        {
            const ValidationError* error =
                result.getError(i);

            if (error == nullptr)
            {
                continue;
            }

            if (error->code != expectedCode)
            {
                continue;
            }

            if (expectedPath != nullptr &&
                strcmp(error->path, expectedPath) != 0)
            {
                continue;
            }

            return true;
        }

        return false;
    }

    // --------------------------------------------------
    // Test rejected JSON and destination preservation
    // --------------------------------------------------

    void testRejectedJson(
        TestFixture& fixture,
        TestStatistics& statistics,
        const char* name,
        ValidationErrorCode expectedCode,
        const char* expectedPath = nullptr)
    {
        prepareDestination(fixture);

        // Capture the destination's original representation.

        fixture.restoredJson.clear();

        const bool snapshotCreated =
            ConfigurationSerializer::serialize(
                fixture.restored,
                fixture.restoredJson,
                false
            );

        if (!snapshotCreated)
        {
            check(
                statistics,
                false,
                "Destination snapshot creation succeeds",
                name
            );

            return;
        }

        const String before =
            fixture.restoredJson.content();

        if (before.length() !=
            fixture.restoredJson.length())
        {
            check(
                statistics,
                false,
                "Destination snapshot allocation succeeds",
                name
            );

            return;
        }

        // Attempt to deserialize invalid JSON.

        fixture.originalJson.rewind();

        const bool accepted =
            ConfigurationSerializer::deserialize(
                fixture.originalJson,
                fixture.restored,
                fixture.validation
            );

        check(
            statistics,
            !accepted,
            "Invalid JSON rejected",
            name
        );

        check(
            statistics,
            !fixture.validation.isValid(),
            "Validation errors reported",
            name
        );

        const bool expectedErrorFound =
            containsValidationError(
                fixture.validation,
                expectedCode,
                expectedPath
            );

        check(
            statistics,
            expectedErrorFound,
            "Expected validation error reported",
            name
        );

        if (!expectedErrorFound)
        {
            printValidationErrors(
                fixture.validation
            );
        }

        // Verify the destination remains unchanged.

        fixture.restoredJson.clear();

        const bool snapshotRestored =
            ConfigurationSerializer::serialize(
                fixture.restored,
                fixture.restoredJson,
                false
            );

        check(
            statistics,
            snapshotRestored &&
            before == fixture.restoredJson.content(),
            "Destination configuration unchanged",
            name
        );
    }

    // --------------------------------------------------
    // Test a raw invalid JSON document
    // --------------------------------------------------

    void testRawInvalidJson(
        TestFixture& fixture,
        TestStatistics& statistics,
        const char* name,
        const char* json,
        ValidationErrorCode expectedCode,
        const char* expectedPath = nullptr)
    {
        fixture.originalJson.clear();

        const size_t length = strlen(json);

        const size_t written =
            fixture.originalJson.write(
                reinterpret_cast<const uint8_t*>(json),
                length
            );

        if (written != length)
        {
            check(
                statistics,
                false,
                "Invalid JSON fixture creation succeeds"
            );

            return;
        }

        testRejectedJson(
            fixture,
            statistics,
            name,
            expectedCode,
            expectedPath
        );
    }

    // --------------------------------------------------
    // Test a modified valid JSON document
    // --------------------------------------------------

    template <typename Mutator>
    void testModifiedJson(
        TestFixture& fixture,
        TestStatistics& statistics,
        const char* name,
        Mutator mutate,
        ValidationErrorCode expectedCode,
        const char* expectedPath = nullptr)
    {
        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        fixture.originalJson.clear();

        if (!ConfigurationSerializer::serialize(
                fixture.source,
                fixture.originalJson,
                false))
        {
            check(
                statistics,
                false,
                "Base JSON creation succeeds"
            );

            return;
        }

        JsonDocument document;

        const DeserializationError error =
            deserializeJson(
                document,
                fixture.originalJson.content()
            );

        if (error)
        {
            check(
                statistics,
                false,
                "Base JSON parsing succeeds"
            );

            return;
        }

        mutate(document);

        if (document.overflowed())
        {
            check(
                statistics,
                false,
                "JSON mutation allocation succeeds"
            );

            return;
        }

        fixture.originalJson.clear();

        const size_t expectedBytes =
            measureJson(document);

        const size_t writtenBytes =
            serializeJson(
                document,
                fixture.originalJson
            );

        if (writtenBytes != expectedBytes)
        {
            check(
                statistics,
                false,
                "Modified JSON creation succeeds"
            );

            return;
        }

        // Release the temporary JSON document before
        // invoking the production deserializer.

        document.clear();
        document.shrinkToFit();

        testRejectedJson(
            fixture,
            statistics,
            name,
            expectedCode,
            expectedPath
        );
    }

    // --------------------------------------------------
    // Malformed JSON and root validation
    // --------------------------------------------------

    void testMalformedJson(
        TestFixture& fixture,
        TestStatistics& statistics)
    {
        testRawInvalidJson(
            fixture,
            statistics,
            "Empty JSON document",
            "",
            ValidationErrorCode::InvalidJson
        );

        testRawInvalidJson(
            fixture,
            statistics,
            "Incomplete JSON document",
            "{\"schemaVersion\":1",
            ValidationErrorCode::InvalidJson
        );

        testRawInvalidJson(
            fixture,
            statistics,
            "Invalid JSON syntax",
            "{\"schemaVersion\":}",
            ValidationErrorCode::InvalidJson
        );

        testRawInvalidJson(
            fixture,
            statistics,
            "Array instead of root object",
            "[]",
            ValidationErrorCode::InvalidType
        );

        testRawInvalidJson(
            fixture,
            statistics,
            "Null root",
            "null",
            ValidationErrorCode::InvalidType
        );

        testRawInvalidJson(
            fixture,
            statistics,
            "Empty root object",
            "{}",
            ValidationErrorCode::MissingProperty,
            "schemaVersion"
        );

        testRawInvalidJson(
            fixture,
            statistics,
            "Excessive JSON nesting",
            "[[[[[[[[[[[[[0]]]]]]]]]]]]]",
            ValidationErrorCode::JsonNestingLimitExceeded
        );
    }

    // --------------------------------------------------
    // Schema and property validation
    // --------------------------------------------------

    void testManualViewSchema(TestFixture& fixture, const ViewRegistry& registry, TestStatistics& statistics)
    {
        ConfigurationDefaults::apply(fixture.restored, ConfigurationProfile::Production);
        fixture.restored.display.manualViewTimeoutMs = 7400;
        fixture.restored.display.views.date.mode = ViewMode::Off;
        fixture.restored.display.brightness.manualPercent = 80;
        fixture.restored.display.brightness.automaticCorrectionPercent = 170;
        fixture.restored.display.overlays.brightness.durationMs = 4500;
        fixture.restored.display.overlays.settings.inactivityTimeoutMs = 12345;
        fixture.restored.display.overlays.settings.editingForegroundColor = MatrixColors::Yellow;
        fixture.restored.display.overlays.settings.appearance.foregroundColor = MatrixColors::Green;
        fixture.restored.sensors.presence.inactivityTimeoutMs = 47000;
        auto& appearance = fixture.restored.display.views.time.appearance;
        appearance.foregroundColor = MatrixColor(9, 8, 7, 6);
        appearance.foregroundBrightness = 130;
        appearance.backgroundColor = MatrixColors::Red;
        appearance.backgroundBrightness = 60;
        appearance.presentation = {ContentAlignment::Right, ContentOverflow::Scroll,
                                   ScrollMode::Once, 13, 1400, 800, 9};
        ViewAppearanceConfig* otherAppearances[] = {
            &fixture.restored.display.views.date.appearance, &fixture.restored.display.views.indoor.appearance,
            &fixture.restored.display.views.outdoor.appearance, &fixture.restored.display.views.text.appearance,
            &fixture.restored.display.overlays.brightness.appearance, &fixture.restored.display.overlays.settings.appearance
        };
        uint8_t offset = 1;
        for (auto* other : otherAppearances)
        {
            other->backgroundColor = {offset, 11, 22, 33};
            other->backgroundBrightness = offset;
            other->presentation.scrollSpeed = 10 + offset++;
        }
        fixture.restored.display.sequence.entries[0].durationMs = 0;
        fixture.restored.display.views.time.mode = ViewMode::Manual;
        fixture.restored.display.views.date.duration = {ViewDurationPolicy::Content, 25, 65000};
        fixture.originalJson.clear();

        bool migrated = true;
        const auto decode = [&]()
        {
            return ConfigurationSerializer::deserialize(
                reinterpret_cast<const uint8_t*>(fixture.originalJson.content().c_str()),
                fixture.originalJson.length(), fixture.restored, fixture.validation, &migrated);
        };

        if (!ConfigurationSerializer::serialize(fixture.restored, fixture.originalJson, false))
        {
            check(statistics, false, "Serialize manual view configuration");
            return;
        }

        check(statistics, decode() && !migrated &&
              fixture.restored.display.manualViewTimeoutMs == 7400 &&
              fixture.restored.display.sequence.entries[0].durationMs == 0,
              "Schema 14 round-trips manual timeout and manual-only entry");
        check(statistics, fixture.restored.display.views.date.mode == ViewMode::Off,
              "Schema 14 preserves disabled view availability");
        check(statistics, appearance.foregroundColor == MatrixColor(9, 8, 7, 6) &&
              appearance.foregroundBrightness == 130 &&
              appearance.backgroundColor == MatrixColors::Red && appearance.backgroundBrightness == 60,
              "Schema 14 round-trips foreground and background appearance");
        check(statistics, appearance.presentation == ContentPresentationConfig{
                    ContentAlignment::Right, ContentOverflow::Scroll, ScrollMode::Once, 13, 1400, 800, 9},
              "Schema 14 round-trips presentation");
        check(statistics, fixture.restored.display.brightness.manualPercent == 80 &&
              fixture.restored.display.brightness.automaticCorrectionPercent == 170 &&
              fixture.restored.display.overlays.brightness.durationMs == 4500,
              "Schema 14 round-trips brightness settings and overlay");
        check(statistics, fixture.restored.display.overlays.settings.inactivityTimeoutMs == 12345 &&
              fixture.restored.display.overlays.settings.appearance.foregroundColor == MatrixColors::Green,
              "Schema 14 round-trips menu appearance and timeout");

        JsonDocument legacy;
        if (deserializeJson(legacy, fixture.originalJson.content()))
        {
            check(statistics, false, "Prepare legacy schema fixtures");
            return;
        }

        check(statistics, fixture.restored.display.overlays.settings.editingForegroundColor == MatrixColors::Yellow,
              "Schema 14 round-trips the editing color");
        useLegacyWeatherViews(legacy);
        JsonDocument schema20 = legacy;
        schema20["schemaVersion"] = 20;
        for (const char* id : {"indoor", "outdoor"})
        {
            auto view = schema20["display"]["views"][id].as<JsonObject>();
            view.remove("foregroundMode");
            view.remove("temperatureGradient");
        }
        uint16_t schema20Version = 0;
        fixture.restoredJson.clear();
        check(statistics, serializeJson(schema20, fixture.restoredJson) != 0 &&
              ConfigurationSerializer::deserialize(
                  reinterpret_cast<const uint8_t*>(fixture.restoredJson.content().c_str()),
                  fixture.restoredJson.length(), fixture.restored, fixture.validation, &migrated, &schema20Version) &&
              migrated && schema20Version == 20 &&
              fixture.restored.display.views.indoor.foreground == TemperatureForeground{} &&
              fixture.restored.display.views.outdoor.foreground == TemperatureForeground::outdoor(),
              "Schema 20 migrates to Fixed with independent default gradients");
        JsonDocument schema19 = legacy;
        schema19["schemaVersion"] = 19;
        useLegacyAppearanceLayers(schema19);
        uint16_t schema19Version = 0;
        fixture.restoredJson.clear();
        check(statistics, serializeJson(schema19, fixture.restoredJson) != 0 &&
              ConfigurationSerializer::deserialize(
                  reinterpret_cast<const uint8_t*>(fixture.restoredJson.content().c_str()),
                  fixture.restoredJson.length(), fixture.restored, fixture.validation, &migrated, &schema19Version) &&
              migrated && schema19Version == 19 && fixture.restored.schemaVersion == ConfigurationLimits::SchemaVersion &&
              appearance.foregroundColor == MatrixColor(9, 8, 7, 6) &&
              appearance.foregroundBrightness == 130 && appearance.backgroundColor == MatrixColors::Red &&
              appearance.backgroundBrightness == 60 &&
              !appearance.globalForeground && !appearance.globalBackground &&
              !fixture.restored.display.appearance.foregroundEnabled &&
              !fixture.restored.display.appearance.backgroundEnabled,
              "Schema 19 preserves local colors and brightness without enabling overrides");

        JsonDocument schema18 = legacy;
        schema18["schemaVersion"] = 18;
        auto text = schema18["display"]["views"]["text"];
        text["text"] = "CUSTOM TEST TEXT";
        text["mode"] = "off";
        text["appearance"]["scrollMode"] = "once";
        text["appearance"]["scrollSpeed"] = 31;
        auto sequence18 = schema18["display"]["sequence"].as<JsonArray>();
        sequence18[0]["id"] = "text";
        sequence18[0]["durationMs"] = 12345;
        sequence18[4]["id"] = "time";
        useLegacyTextView(schema18);
        uint16_t schema18Version = 0;
        fixture.restoredJson.clear();
        check(statistics, serializeJson(schema18, fixture.restoredJson) != 0 &&
              ConfigurationSerializer::deserialize(
                  reinterpret_cast<const uint8_t*>(fixture.restoredJson.content().c_str()),
                  fixture.restoredJson.length(), fixture.restored, fixture.validation, &migrated, &schema18Version) &&
              migrated && schema18Version == 18 && fixture.restored.schemaVersion == ConfigurationLimits::SchemaVersion &&
              std::strcmp(fixture.restored.display.views.text.text, "CUSTOM TEST TEXT") == 0 &&
              fixture.restored.display.views.text.mode == ViewMode::Off &&
              fixture.restored.display.views.text.appearance.presentation.scrollMode == ScrollMode::Once &&
              fixture.restored.display.views.text.appearance.presentation.scrollSpeed == 31 &&
              std::strcmp(fixture.restored.display.sequence.entries[0].id, "text") == 0 &&
              fixture.restored.display.sequence.entries[0].durationMs == 12345 &&
              std::strcmp(fixture.restored.display.sequence.entries[4].id, "time") == 0,
              "Schema 18 migrates the Text view and sequence references");

        useLegacyTextView(legacy);
        useLegacyWiFi(legacy);
        useLegacyRegionalFields(legacy);
        JsonDocument schema16 = legacy;
        schema16["schemaVersion"] = 16;
        schema16["device"]["location"]["postalCode"] = "00123";
        schema16["device"]["location"]["name"] = "Adliswil";
        schema16["device"]["location"]["latitude"] = 47.30997;
        schema16["device"]["location"]["longitude"] = 8.52462;
        schema16["display"]["views"]["time"]["use24HourFormat"] = false;
        schema16["display"]["views"]["date"]["format"] = "monthDay";
        fixture.restoredJson.clear();
        uint16_t schema16Version = 0;
        check(statistics, serializeJson(schema16, fixture.restoredJson) != 0 &&
              ConfigurationSerializer::deserialize(
                  reinterpret_cast<const uint8_t*>(fixture.restoredJson.content().c_str()),
                  fixture.restoredJson.length(), fixture.restored, fixture.validation, &migrated, &schema16Version) &&
              migrated && schema16Version == 16 && fixture.restored.schemaVersion == ConfigurationLimits::SchemaVersion &&
              std::strcmp(fixture.restored.device.location.searchTerm, "00123") == 0 &&
              std::strcmp(fixture.restored.device.location.name, "Adliswil") == 0 &&
              fixture.restored.device.location.resolved && fixture.restored.device.location.latitude == 47.30997 &&
              fixture.restored.device.location.longitude == 8.52462 &&
              !fixture.restored.display.use24HourFormat && fixture.restored.display.dateFormat == DateFormat::MonthDay &&
              fixture.restored.sensors.presence.inactivityTimeoutMs == 47000,
              "Migrate schema 16 location and regional settings");
        JsonDocument canonical;
        check(statistics, ConfigurationSerializer::buildDocument(fixture.restored, canonical) &&
              canonical["device"]["location"]["postalCode"].isUnbound() &&
              canonical["display"]["views"]["time"]["use24HourFormat"].isUnbound() &&
              canonical["display"]["views"]["date"]["format"].isUnbound(),
              "Canonical serialization removes relocated legacy keys");

        const auto useLegacyUnits = [](JsonDocument& document)
        {
            auto display = document["display"];
            const auto indoor = display["temperatureUnit"].as<const char*>();
            display["views"]["indoor"]["unit"] = indoor;
            display["views"]["outdoor"]["unit"] = !std::strcmp(indoor, "celsius") ? "fahrenheit" : "celsius";
            display.remove("temperatureUnit");
        };
        JsonDocument schema15 = legacy;
        schema15["schemaVersion"] = 15;
        useLegacyUnits(schema15);
        fixture.restoredJson.clear();
        check(statistics, serializeJson(schema15, fixture.restoredJson) != 0 &&
              ConfigurationSerializer::deserialize(
                  reinterpret_cast<const uint8_t*>(fixture.restoredJson.content().c_str()),
                  fixture.restoredJson.length(), fixture.restored, fixture.validation, &migrated) && migrated &&
              fixture.restored.display.temperatureUnit == TemperatureUnit::Celsius,
              "Schema 15 migration prefers the indoor unit when preferences differ");
        fixture.restoredJson.clear();
        check(statistics, ConfigurationSerializer::serialize(fixture.restored, fixture.restoredJson, false) &&
              fixture.originalJson.content() == fixture.restoredJson.content(),
              "Schema 15 migration preserves unrelated settings");

        JsonDocument schema14 = legacy;
        useLegacyUnits(schema14);
        schema14["schemaVersion"] = 14;
        schema14["sensors"].remove("temperature");
        fixture.restoredJson.clear();
        check(statistics, serializeJson(schema14, fixture.restoredJson) != 0 &&
              ConfigurationSerializer::deserialize(
                  reinterpret_cast<const uint8_t*>(fixture.restoredJson.content().c_str()),
                  fixture.restoredJson.length(), fixture.restored, fixture.validation, &migrated) && migrated &&
              fixture.restored.sensors.temperature.enabled &&
              fixture.restored.sensors.temperature.sampleIntervalMs == 2000 &&
              fixture.restored.sensors.temperature.retryIntervalMs == 5000 &&
              fixture.restored.sensors.temperature.staleTimeoutMs == 10000 &&
              fixture.restored.sensors.temperature.failureThreshold == 3 &&
              fixture.restored.sensors.presence.inactivityTimeoutMs == 47000,
              "Schema 14 adds temperature defaults and keeps saved presence policy");
        fixture.restoredJson.clear();
        check(statistics, ConfigurationSerializer::serialize(fixture.restored, fixture.restoredJson, false) &&
              fixture.originalJson.content() == fixture.restoredJson.content(),
              "Temperature migration round-trips without changing unrelated values");

        JsonDocument schema13 = legacy;
        useLegacyUnits(schema13);
        schema13["schemaVersion"] = 13;
        schema13["sensors"].remove("temperature");
        useLegacyAppearance(schema13);
        fixture.restoredJson.clear();
        const bool encodedLegacy = serializeJson(schema13, fixture.restoredJson) != 0;
        uint16_t sourceVersion = 0;
        check(statistics, encodedLegacy &&
              ConfigurationSerializer::deserialize(
                  reinterpret_cast<const uint8_t*>(fixture.restoredJson.content().c_str()),
                  fixture.restoredJson.length(), fixture.restored, fixture.validation, &migrated, &sourceVersion) &&
              migrated && sourceVersion == 13 && fixture.restored.sensors.presence.inactivityTimeoutMs == 47000,
              "Migrate schema 13 with distinct appearance for every component");
        fixture.restoredJson.clear();
        check(statistics, ConfigurationSerializer::serialize(fixture.restored, fixture.restoredJson, false) &&
              fixture.originalJson.content() == fixture.restoredJson.content(),
              "Schema 13 migration preserves the entire effective configuration");
        legacy["display"]["overlays"]["settings"].remove("editingForegroundColor");
        fixture.originalJson.clear();
        check(statistics, serializeJson(legacy, fixture.originalJson) != 0 && decode() && !migrated &&
              fixture.restored.display.overlays.settings.editingForegroundColor == MatrixColor(255, 191, 0, 0),
              "Schema 14 defaults the optional editing color");

        check(statistics, fixture.restored.display.views.date.duration.policy == ViewDurationPolicy::Content &&
              fixture.restored.display.views.date.duration.minimumDurationMs == 25 &&
              fixture.restored.display.views.date.duration.maximumDurationMs == 65000,
              "Schema 14 round-trips per-view timing");

        fixture.restored.display.views.date.duration.maximumDurationMs = 24;
        check(statistics, !ConfigurationValidator::validate(fixture.restored, registry, fixture.validation) &&
              containsValidationError(fixture.validation, ValidationErrorCode::ValueOutOfRange,
                       "display.views.date.maximumDurationMs"),
              "Reject a duration maximum shorter than its minimum");

        legacy["schemaVersion"] = 12;
        useLegacyUnits(legacy);
        legacy["sensors"].remove("temperature");
        useLegacyAppearance(legacy);
        useLegacyPresence(legacy, false);
        fixture.originalJson.clear();
        check(statistics, serializeJson(legacy, fixture.originalJson) != 0 && decode() && migrated &&
              !fixture.restored.sensors.presence.enabled &&
              fixture.restored.sensors.presence.retryIntervalMs == 5000 &&
              fixture.restored.sensors.presence.inactiveMode == PresenceInactiveMode::Dimmed &&
              fixture.restored.display.brightness.automaticCorrectionPercent == 170 &&
              fixture.restored.display.manualViewTimeoutMs == 7400,
              "Schema 12 preserves enablement and unrelated settings while moving presence to sensors");

        legacy["schemaVersion"] = 11;
        useLegacyBrightness(legacy);
        fixture.originalJson.clear();
        check(statistics, serializeJson(legacy, fixture.originalJson) != 0 && decode() && migrated &&
              fixture.restored.display.brightness.automaticCorrectionPercent == 170 &&
              fixture.restored.display.brightness.fallbackBrightnessPercent == 20 &&
              fixture.restored.display.brightness.curvePointCount == 10 &&
              fixture.restored.display.brightness.filter.riseTimeConstantMs == 2000 &&
              fixture.restored.display.brightness.hysteresis.relativePercent == 3,
              "Schema 11 preserves user brightness and initializes automatic policy");

        legacy["schemaVersion"] = 10;
        useLegacyAmbientLight(legacy, false, 750);
        fixture.originalJson.clear();
        check(statistics, serializeJson(legacy, fixture.originalJson) != 0 && decode() && migrated &&
              !fixture.restored.sensors.ambientLight.enabled &&
              fixture.restored.sensors.ambientLight.sampleIntervalMs == 750 &&
              fixture.restored.sensors.ambientLight.retryIntervalMs == 5000 &&
              fixture.restored.sensors.ambientLight.staleTimeoutMs == 3000 &&
              fixture.restored.sensors.ambientLight.failureThreshold == 3 &&
              fixture.restored.display.views.date.duration.policy == ViewDurationPolicy::Content,
              "Schema 10 moves ambient settings under sensors and preserves unrelated settings");

        legacy["schemaVersion"] = 9;
        for (JsonPair pair : legacy["display"]["views"].as<JsonObject>())
        {
            auto view = pair.value().as<JsonObject>();
            view.remove("durationPolicy");
            view.remove("minimumDurationMs");
            view.remove("maximumDurationMs");
        }
        fixture.originalJson.clear();
        check(statistics, serializeJson(legacy, fixture.originalJson) != 0 && decode() && migrated &&
              fixture.restored.display.views.date.mode == ViewMode::Off &&
              fixture.restored.display.views.date.duration.policy == ViewDurationPolicy::Timed &&
              fixture.restored.display.views.text.duration.policy == ViewDurationPolicy::Extended &&
              fixture.restored.display.views.text.duration.minimumDurationMs == 3000 &&
              fixture.restored.display.views.text.duration.maximumDurationMs == 120000 &&
              fixture.restored.display.manualViewTimeoutMs == 7400 &&
              fixture.restored.display.sequence.entries[0].durationMs == 0,
              "Schema 9 migrates to default policies without changing availability or timeouts");

        legacy["schemaVersion"] = 8;
        auto legacyViews = legacy["display"]["views"];
        for (JsonPair pair : legacyViews.as<JsonObject>())
        {
            pair.value().as<JsonObject>().remove("mode");
            pair.value()["enabled"] = true;
        }
        auto legacySequence = legacy["display"]["sequence"].as<JsonArray>();
        for (auto entry : legacySequence)
            entry["enabled"] = true;
        legacyViews["indoor"]["enabled"] = false;
        legacyViews["outdoor"]["enabled"] = false;
        legacySequence[1]["enabled"] = false;
        legacySequence[3]["enabled"] = false;
        legacySequence.remove(4);
        fixture.originalJson.clear();
        check(statistics, serializeJson(legacy, fixture.originalJson) != 0 && decode() && migrated &&
              fixture.restored.display.views.modes() == ViewModes{
                    ViewMode::Manual, ViewMode::Manual, ViewMode::Off, ViewMode::Off, ViewMode::Manual,
                    ViewMode::Manual, ViewMode::Manual} &&
              fixture.restored.display.sequence.entryCount == 6 &&
              std::strcmp(fixture.restored.display.sequence.entries[3].id, "outdoor") == 0,
              "Schema 8 preserves positions and resolves zero-duration, disabled and absent views");

        legacyViews["scrolling"]["enabled"] = false;
        legacyViews["outdoor"]["enabled"] = true;
        legacySequence[3]["enabled"] = true;
        fixture.originalJson.clear();
        check(statistics, serializeJson(legacy, fixture.originalJson) != 0 && decode() &&
              fixture.restored.display.views.outdoor.mode == ViewMode::Auto &&
              fixture.restored.display.views.text.mode == ViewMode::Off,
              "Schema 8 migrates enabled positive slots and absent disabled views");

        JsonObject scrolling = legacySequence.add<JsonObject>();
        scrolling["id"] = "scrolling";
        scrolling["durationMs"] = 7000;
        scrolling["enabled"] = true;
        legacySequence[1]["enabled"] = true;
        legacy["schemaVersion"] = 7;
        for (JsonPair pair : legacyViews.as<JsonObject>())
            pair.value().as<JsonObject>().remove("enabled");
        fixture.originalJson.clear();
        check(statistics, serializeJson(legacy, fixture.originalJson) != 0 && decode() && migrated &&
              fixture.restored.display.views.time.mode == ViewMode::Manual &&
              fixture.restored.display.views.date.mode == ViewMode::Auto,
              "Older schemas use their sequence flags and zero-duration semantics");

        legacy["schemaVersion"] = 6;
        legacy["display"].remove("settingsMenu");
        fixture.originalJson.clear();
        check(statistics, serializeJson(legacy, fixture.originalJson) != 0 && decode() && migrated &&
              fixture.restored.display.overlays.settings.inactivityTimeoutMs == 60000 &&
              fixture.restored.display.overlays.settings.appearance.foregroundColor == MatrixColors::Cyan &&
              fixture.restored.display.overlays.brightness.durationMs == 4500 &&
              fixture.restored.display.brightness.automaticCorrectionPercent == 170,
              "Schema 6 migration defaults the menu and preserves brightness");

        legacy["schemaVersion"] = 5;
        legacy["display"].remove("brightnessOverlay");
        legacy["display"]["brightness"].remove("manualPercent");
        legacy["display"]["brightness"].remove("automaticCorrectionPercent");
        legacy["display"]["brightness"]["manualLevel"] = 64;
        fixture.originalJson.clear();
        check(statistics, serializeJson(legacy, fixture.originalJson) != 0 && decode() &&
              migrated && fixture.restored.display.brightness.manualPercent == 25 &&
              fixture.restored.display.brightness.automaticCorrectionPercent == 100 &&
              fixture.restored.display.overlays.brightness.durationMs == 3000 &&
              fixture.restored.display.overlays.brightness.appearance.presentation.scrollStartDelayMs == 500,
              "Schema 5 brightness migration preserves level and adds correction and overlay defaults");

        legacy["schemaVersion"] = 4;
        legacy["display"]["views"]["scrolling"]["pixelsPerSecond"] = 23;
        for (JsonPair pair : legacy["display"]["views"].as<JsonObject>())
        {
            JsonObject view = pair.value().as<JsonObject>();
            for (const char* property : {"alignment", "overflow", "scrollMode", "scrollSpeed",
                                         "scrollStartDelayMs", "scrollEndDelayMs", "scrollGapPixels"})
                view.remove(property);
        }
        fixture.originalJson.clear();
        check(statistics, serializeJson(legacy, fixture.originalJson) != 0 && decode() &&
              migrated && appearance.presentation == ContentPresentationConfig{} &&
              appearance.backgroundBrightness == 60 &&
              fixture.restored.display.views.text.appearance.presentation == ContentPresentationConfig{
                  ContentAlignment::Left, ContentOverflow::Scroll, ScrollMode::Loop,
                  23, 0, 0, BoardConfig::MATRIX_WIDTH} &&
              fixture.restored.display.manualViewTimeoutMs == 7400,
              "Schema 4 migration defaults presentation and preserves appearance and scrolling speed");

        legacy["schemaVersion"] = 3;
        for (JsonPair pair : legacy["display"]["views"].as<JsonObject>())
        {
            JsonObject view = pair.value().as<JsonObject>();
            view["color"] = view["foregroundColor"];
            view.remove("foregroundColor");
            view.remove("foregroundBrightness");
            view.remove("backgroundColor");
            view.remove("backgroundBrightness");
        }
        fixture.originalJson.clear();
        check(statistics, serializeJson(legacy, fixture.originalJson) != 0 && decode() &&
              migrated && fixture.restored.display.manualViewTimeoutMs == 7400 &&
              appearance.foregroundColor == MatrixColor(9, 8, 7, 6) &&
              appearance.foregroundBrightness == 255 &&
              appearance.backgroundColor == MatrixColors::Black && appearance.backgroundBrightness == 0,
              "Schema 3 migration preserves foreground color and defaults new appearance");

        legacy["schemaVersion"] = 2;
        legacy["display"].remove("manualViewTimeoutMs");
        legacy["display"]["sequence"][0]["durationMs"] = 3456;
        legacy["device"]["location"]["postalCode"] = "8002";
        fixture.originalJson.clear();
        check(statistics, serializeJson(legacy, fixture.originalJson) != 0 && decode() &&
              migrated && fixture.restored.schemaVersion == ConfigurationLimits::SchemaVersion &&
              fixture.restored.display.manualViewTimeoutMs == 5000 &&
              fixture.restored.display.sequence.entries[0].durationMs == 3456 &&
              std::strcmp(fixture.restored.device.location.searchTerm, "8002") == 0,
              "Schema 2 migration adds timeout and preserves sequence and location");
    }

    void testSchemaAndProperties(
        TestFixture& fixture,
        TestStatistics& statistics)
    {
        using Code = ValidationErrorCode;

        testModifiedJson(
            fixture, statistics, "Legacy scrolling speed rejected in schema 5",
            [](JsonDocument& doc) { doc["display"]["views"]["text"]["pixelsPerSecond"] = 23; },
            Code::UnknownProperty, "display.views.text.pixelsPerSecond"
        );

        testModifiedJson(
            fixture, statistics, "Unsupported alignment",
            [](JsonDocument& doc) { doc["display"]["views"]["time"]["appearance"]["alignment"] = "middle"; },
            Code::InvalidEnumValue, "display.views.time.appearance.alignment"
        );
        testModifiedJson(
            fixture, statistics, "Reject flat schema 14 view appearance",
            [](JsonDocument& doc) { doc["display"]["views"]["time"]["foregroundColor"] = "white"; },
            Code::UnknownProperty, "display.views.time.foregroundColor"
        );
        testModifiedJson(
            fixture, statistics, "Reject unknown overlay appearance property",
            [](JsonDocument& doc) { doc["display"]["overlays"]["settings"]["appearance"]["mode"] = "off"; },
            Code::UnknownProperty, "display.overlays.settings.appearance.mode"
        );
        testModifiedJson(
            fixture, statistics, "Scroll speed overflow",
            [](JsonDocument& doc) { doc["display"]["views"]["time"]["appearance"]["scrollSpeed"] = 65536; },
            Code::ValueOutOfRange, "display.views.time.appearance.scrollSpeed"
        );

        testModifiedJson(
            fixture, statistics, "Foreground brightness overflow",
            [](JsonDocument& doc) { doc["display"]["views"]["time"]["appearance"]["foreground"]["brightness"] = 256; },
            Code::ValueOutOfRange, "display.views.time.appearance.foreground.brightness"
        );

        testModifiedJson(
            fixture, statistics, "Negative background brightness",
            [](JsonDocument& doc) { doc["display"]["views"]["date"]["appearance"]["background"]["solid"]["brightness"] = -1; },
            Code::ValueOutOfRange, "display.views.date.appearance.background.solid.brightness"
        );

        testModifiedJson(
            fixture, statistics, "Missing manual view timeout",
            [](JsonDocument& doc) { doc["display"].remove("manualViewTimeoutMs"); },
            Code::MissingProperty, "display.manualViewTimeoutMs"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Missing schema version",
            [](JsonDocument& doc)
            {
                doc.remove("schemaVersion");
            },
            Code::MissingProperty,
            "schemaVersion"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Unsupported schema version",
            [](JsonDocument& doc)
            {
                doc["schemaVersion"] = ConfigurationLimits::SchemaVersion + 1;
            },
            Code::UnsupportedSchemaVersion,
            "schemaVersion"
        );

        testModifiedJson(
            fixture,
            statistics,
            "String schema version",
            [](JsonDocument& doc)
            {
                doc["schemaVersion"] = "1";
            },
            Code::InvalidType,
            "schemaVersion"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Schema version overflow",
            [](JsonDocument& doc)
            {
                doc["schemaVersion"] = 65536;
            },
            Code::UnsupportedSchemaVersion,
            "schemaVersion"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Schema version exceeds 32-bit range",
            [](JsonDocument& doc)
            {
                doc["schemaVersion"] = 4294967296ULL;
            },
            Code::UnsupportedSchemaVersion,
            "schemaVersion"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Maximum unsigned 64-bit schema version",
            [](JsonDocument& doc)
            {
                doc["schemaVersion"] = 18446744073709551615ULL;
            },
            Code::UnsupportedSchemaVersion,
            "schemaVersion"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Unknown root property",
            [](JsonDocument& doc)
            {
                doc["unexpected"] = true;
            },
            Code::UnknownProperty,
            "unexpected"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Missing device section",
            [](JsonDocument& doc)
            {
                doc.remove("device");
            },
            Code::MissingProperty,
            "device"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Missing nested property",
            [](JsonDocument& doc)
            {
                doc["services"]["wifi"]
                    .as<JsonObject>()
                    .remove("pollIntervalMs");
            },
            Code::MissingProperty,
            "services.wifi.pollIntervalMs"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Unknown nested property",
            [](JsonDocument& doc)
            {
                doc["services"]["wifi"]["unexpected"] =
                    true;
            },
            Code::UnknownProperty,
            "services.wifi.unexpected"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Credentials in configuration JSON",
            [](JsonDocument& doc)
            {
                doc["services"]["wifi"]["password"] =
                    "test-only";
            },
            Code::UnknownProperty,
            "services.wifi.password"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Null required property",
            [](JsonDocument& doc)
            {
                doc["device"]["name"] = nullptr;
            },
            Code::InvalidType,
            "device.name"
        );
    }

    // --------------------------------------------------
    // Strict type and numeric validation
    // --------------------------------------------------

    void testTypesAndNumbers(
        TestFixture& fixture,
        TestStatistics& statistics)
    {
        using Code = ValidationErrorCode;

        testModifiedJson(
            fixture,
            statistics,
            "Array instead of object",
            [](JsonDocument& doc)
            {
                doc["services"].to<JsonArray>();
            },
            Code::InvalidType,
            "services"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Object instead of array",
            [](JsonDocument& doc)
            {
                doc["display"]["sequence"]
                    .to<JsonObject>();
            },
            Code::InvalidType,
            "display.sequence"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Integer instead of boolean",
            [](JsonDocument& doc)
            {
                doc["services"]["wifi"]["enabled"] = 1;
            },
            Code::InvalidType,
            "services.wifi.enabled"
        );

        testModifiedJson(
            fixture,
            statistics,
            "String instead of boolean",
            [](JsonDocument& doc)
            {
                doc["services"]["wifi"]["enabled"] =
                    "true";
            },
            Code::InvalidType,
            "services.wifi.enabled"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Boolean instead of integer",
            [](JsonDocument& doc)
            {
                doc["display"]["brightness"]["manualPercent"] =
                    true;
            },
            Code::InvalidType,
            "display.brightness.manualPercent"
        );

        testModifiedJson(
            fixture,
            statistics,
            "String instead of integer",
            [](JsonDocument& doc)
            {
                doc["display"]["brightness"]["manualPercent"] =
                    "64";
            },
            Code::InvalidType,
            "display.brightness.manualPercent"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Fractional integer value",
            [](JsonDocument& doc)
            {
                doc["display"]["brightness"]["manualPercent"] =
                    64.5;
            },
            Code::InvalidType,
            "display.brightness.manualPercent"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Negative unsigned integer",
            [](JsonDocument& doc)
            {
                doc["display"]["brightness"]["manualPercent"] =
                    -1;
            },
            Code::ValueOutOfRange,
            "display.brightness.manualPercent"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Unsigned 8-bit overflow",
            [](JsonDocument& doc)
            {
                doc["display"]["brightness"]["manualPercent"] =
                    256;
            },
            Code::ValueOutOfRange,
            "display.brightness.manualPercent"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Unsigned 16-bit overflow",
            [](JsonDocument& doc)
            {
                doc["display"]["views"]["text"]["appearance"]
                ["scrollSpeed"] = 65536;
            },
            Code::ValueOutOfRange,
            "display.views.text.appearance.scrollSpeed"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Unsigned 32-bit overflow",
            [](JsonDocument& doc)
            {
                doc["services"]["wifi"]
                ["connectionTimeoutMs"] = 4294967296ULL;
            },
            Code::ValueOutOfRange,
            "services.wifi.connectionTimeoutMs"
        );

        testModifiedJson(
            fixture,
            statistics,
            "String instead of lux value",
            [](JsonDocument& doc)
            {
                doc["display"]["brightness"]["curve"]
                [0]["lux"] = "100";
            },
            Code::InvalidType,
            "display.brightness.curve[0].lux"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Floating-point overflow",
            [](JsonDocument& doc)
            {
                doc["display"]["brightness"]["curve"]
                [0]["lux"] = 1.0e40;
            },
            Code::ValueOutOfRange,
            "display.brightness.curve[0].lux"
        );
    }

    // --------------------------------------------------
    // String, enumeration and color validation
    // --------------------------------------------------

    void testStringsEnumsAndColors(
        TestFixture& fixture,
        TestStatistics& statistics)
    {
        using Code = ValidationErrorCode;

        testModifiedJson(
            fixture,
            statistics,
            "Integer instead of string",
            [](JsonDocument& doc)
            {
                doc["device"]["name"] = 123;
            },
            Code::InvalidType,
            "device.name"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Oversized device name",
            [](JsonDocument& doc)
            {
                char value[
                    ConfigurationLimits::MaxDeviceNameLength + 2
                ];

                fillMaximumString(value, 'X');

                doc["device"]["name"] = String(value);
            },
            Code::InvalidString,
            "device.name"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Canonical Wi-Fi configuration rejects SSID",
            [](JsonDocument& doc) { doc["services"]["wifi"]["ssid"] = "Legacy"; },
            Code::UnknownProperty,
            "services.wifi.ssid"
        );

        testModifiedJson(
            fixture, statistics, "Canonical Wi-Fi configuration rejects channel",
            [](JsonDocument& doc) { doc["services"]["wifi"]["channel"] = 6; },
            Code::UnknownProperty, "services.wifi.channel"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Oversized Text view content",
            [](JsonDocument& doc)
            {
                char value[
                    ConfigurationLimits::MaxTextLength + 2
                ];

                fillMaximumString(value, 'X');

                doc["display"]["views"]["text"]["text"] =
                    String(value);
            },
            Code::InvalidString,
            "display.views.text.text"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Invalid brightness mode",
            [](JsonDocument& doc)
            {
                doc["display"]["brightness"]["mode"] =
                    "adaptive";
            },
            Code::InvalidEnumValue,
            "display.brightness.mode"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Invalid date format",
            [](JsonDocument& doc)
            {
                doc["display"]["dateFormat"] =
                    "yearMonthDay";
            },
            Code::InvalidEnumValue,
            "display.dateFormat"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Invalid temperature unit",
            [](JsonDocument& doc)
            {
                doc["display"]["temperatureUnit"] =
                    "kelvin";
            },
            Code::InvalidEnumValue,
            "display.temperatureUnit"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Incorrect enum capitalization",
            [](JsonDocument& doc)
            {
                doc["display"]["brightness"]["mode"] =
                    "Automatic";
            },
            Code::InvalidEnumValue,
            "display.brightness.mode"
        );

        testModifiedJson(
            fixture,
            statistics,
            "RGB instead of RGBW color",
            [](JsonDocument& doc)
            {
                doc["display"]["views"]["time"]["appearance"]["foreground"]["color"] =
                    "#FFFFFF";
            },
            Code::InvalidValue,
            "display.views.time.appearance.foreground.color"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Missing color prefix",
            [](JsonDocument& doc)
            {
                doc["display"]["views"]["time"]["appearance"]["foreground"]["color"] =
                    "FFFFFFFF";
            },
            Code::InvalidValue,
            "display.views.time.appearance.foreground.color"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Invalid hexadecimal color",
            [](JsonDocument& doc)
            {
                doc["display"]["views"]["time"]["appearance"]["foreground"]["color"] =
                    "#GGFFFFFF";
            },
            Code::InvalidValue,
            "display.views.time.appearance.foreground.color"
        );
    }

    // --------------------------------------------------
    // Array validation
    // --------------------------------------------------

    void testArrays(
        TestFixture& fixture,
        TestStatistics& statistics)
    {
        using Code = ValidationErrorCode;

        testModifiedJson(
            fixture,
            statistics,
            "Insufficient NTP servers",
            [](JsonDocument& doc)
            {
                doc["services"]["dateTime"]["ntpServers"]
                    .as<JsonArray>()
                    .remove(2);
            },
            Code::InvalidArrayCount,
            "services.dateTime.ntpServers"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Excessive NTP servers",
            [](JsonDocument& doc)
            {
                doc["services"]["dateTime"]["ntpServers"]
                    .as<JsonArray>()
                    .add("extra.example.com");
            },
            Code::InvalidArrayCount,
            "services.dateTime.ntpServers"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Invalid NTP array element",
            [](JsonDocument& doc)
            {
                doc["services"]["dateTime"]["ntpServers"]
                [1] = 123;
            },
            Code::InvalidType,
            "services.dateTime.ntpServers[1]"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Empty brightness curve",
            [](JsonDocument& doc)
            {
                doc["display"]["brightness"]["curve"]
                    .as<JsonArray>()
                    .clear();
            },
            Code::InvalidArrayCount,
            "display.brightness.curve"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Single-point brightness curve",
            [](JsonDocument& doc)
            {
                JsonArray curve =
                    doc["display"]["brightness"]["curve"]
                        .as<JsonArray>();

                curve.clear();

                JsonObject point =
                    curve.add<JsonObject>();

                point["lux"] = 0;
                point["brightnessPercent"] = 2;
            },
            Code::InvalidArrayCount,
            "display.brightness.curve"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Excessive brightness curve points",
            [](JsonDocument& doc)
            {
                JsonArray curve =
                    doc["display"]["brightness"]["curve"]
                        .as<JsonArray>();

                while (curve.size() <=
                    ConfigurationLimits::MaxBrightnessCurvePoints)
                {
                    JsonObject point =
                        curve.add<JsonObject>();

                    if (point.isNull())
                    {
                        break;
                    }

                    point["lux"] = 3000;
                    point["brightnessPercent"] = 255;
                }
            },
            Code::InvalidArrayCount,
            "display.brightness.curve"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Missing brightness curve property",
            [](JsonDocument& doc)
            {
                doc["display"]["brightness"]["curve"]
                [0].as<JsonObject>().remove("brightnessPercent");
            },
            Code::MissingProperty,
            "display.brightness.curve[0].brightnessPercent"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Empty display sequence",
            [](JsonDocument& doc)
            {
                doc["display"]["sequence"]
                    .as<JsonArray>()
                    .clear();
            },
            Code::InvalidArrayCount,
            "display.sequence"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Excessive display sequence entries",
            [](JsonDocument& doc)
            {
                JsonArray sequence =
                    doc["display"]["sequence"]
                        .as<JsonArray>();

                while (sequence.size() <=
                    ConfigurationLimits::MaxDisplaySequenceEntries)
                {
                    JsonObject entry =
                        sequence.add<JsonObject>();

                    if (entry.isNull())
                    {
                        break;
                    }

                    entry["id"] = "time";
                    entry["durationMs"] = 10000;
                }
            },
            Code::InvalidArrayCount,
            "display.sequence"
        );

        testModifiedJson(fixture, statistics, "Reject obsolete sequence field",
            [](JsonDocument& doc) { doc["display"]["sequence"][0]["enabled"] = true; },
            Code::UnknownProperty, "display.sequence[0].enabled");
        testModifiedJson(fixture, statistics, "Reject unknown view mode",
            [](JsonDocument& doc) { doc["display"]["views"]["time"]["mode"] = "unknown"; },
            Code::InvalidEnumValue, "display.views.time.mode");

        testModifiedJson(
            fixture,
            statistics,
            "Invalid sequence array element",
            [](JsonDocument& doc)
            {
                doc["display"]["sequence"][0] = 123;
            },
            Code::InvalidType,
            "display.sequence[0]"
        );

        testModifiedJson(
            fixture,
            statistics,
            "Unknown sequence entry property",
            [](JsonDocument& doc)
            {
                doc["display"]["sequence"]
                [0]["unexpected"] = true;
            },
            Code::UnknownProperty,
            "display.sequence[0].unexpected"
        );
    }

    // --------------------------------------------------
    // Trailing content validation
    // --------------------------------------------------

    void testTrailingContent(
        TestFixture& fixture,
        TestStatistics& statistics)
    {
        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        fixture.originalJson.clear();

        if (!ConfigurationSerializer::serialize(
                fixture.source,
                fixture.originalJson,
                false))
        {
            check(
                statistics,
                false,
                "Trailing content fixture creation succeeds"
            );

            return;
        }

        const char* trailing = " garbage";

        if (fixture.originalJson.write(
                reinterpret_cast<const uint8_t*>(trailing),
                strlen(trailing)) != strlen(trailing))
        {
            check(
                statistics,
                false,
                "Trailing content append succeeds"
            );

            return;
        }

        testRejectedJson(
            fixture,
            statistics,
            "Unexpected trailing content",
            ValidationErrorCode::InvalidJson
        );
    }

    // --------------------------------------------------
    // Semantic validation separation
    // --------------------------------------------------

    void testSemanticSeparation(
        TestFixture& fixture,
        const ViewRegistry& registry,
        TestStatistics& statistics)
    {
        Serial.println();
        Serial.println(
            "[TEST] Deserialization and semantic validation"
        );

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        // Both values are valid uint8_t values.
        // Their relationship is semantically invalid.

        fixture.source.display.brightness.minBrightnessPercent = 90;
        fixture.source.display.brightness.maxBrightnessPercent = 50;

        fixture.originalJson.clear();

        const bool serialized =
            ConfigurationSerializer::serialize(
                fixture.source,
                fixture.originalJson,
                false
            );

        check(
            statistics,
            serialized,
            "Structurally valid configuration serialized"
        );

        if (!serialized)
        {
            return;
        }

        fixture.originalJson.rewind();

        const bool deserialized =
            ConfigurationSerializer::deserialize(
                fixture.originalJson,
                fixture.restored,
                fixture.validation
            );

        check(
            statistics,
            deserialized,
            "Structurally valid configuration deserialized"
        );

        if (!deserialized)
        {
            printValidationErrors(
                fixture.validation
            );

            return;
        }

        check(
            statistics,
            fixture.validation.isValid(),
            "No structural deserialization errors"
        );

        check(
            statistics,
            fixture.restored.display.brightness.minBrightnessPercent == 90 &&
            fixture.restored.display.brightness.maxBrightnessPercent == 50,
            "Original numeric values preserved"
        );

        const bool semanticallyValid =
            ConfigurationValidator::validate(
                fixture.restored,
                registry,
                fixture.validation
            );

        check(
            statistics,
            !semanticallyValid,
            "Semantic validator rejects conflicting values"
        );

        check(
            statistics,
            !fixture.validation.isValid(),
            "Semantic validation errors reported"
        );
    }

    // --------------------------------------------------
    // Independent field verification
    // --------------------------------------------------

    void testIndependentFields(
        TestFixture& fixture,
        TestStatistics& statistics)
    {
        Serial.println();
        Serial.println(
            "[TEST] Independent field verification"
        );

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        applyCustomConfiguration(
            fixture.source
        );

        fixture.originalJson.clear();

        const bool serialized =
            ConfigurationSerializer::serialize(
                fixture.source,
                fixture.originalJson,
                false
            );

        check(
            statistics,
            serialized,
            "Custom configuration serialized"
        );

        if (!serialized)
        {
            return;
        }

        fixture.originalJson.rewind();

        const bool deserialized =
            ConfigurationSerializer::deserialize(
                fixture.originalJson,
                fixture.restored,
                fixture.validation
            );

        check(
            statistics,
            deserialized,
            "Custom configuration deserialized"
        );

        if (!deserialized)
        {
            printValidationErrors(
                fixture.validation
            );

            return;
        }

        const auto& config = fixture.restored;

        check(
            statistics,
            strcmp(
                config.device.name,
                "Custom Matrix Clock"
            ) == 0,
            "Device name restored"
        );

        check(
            statistics,
            config.services.wifi.enabled &&
            config.services.wifi.connectionTimeoutMs == 20000 &&
            config.services.wifi.reconnectDelayMs == 8000 &&
            config.services.wifi.pollIntervalMs == 500,
            "Wi-Fi settings restored"
        );

        check(
            statistics,
            strcmp(
                config.services.dateTime.timezone,
                "UTC0"
            ) == 0 &&
            config.services.dateTime.ntpServers[2][0] == '\0',
            "Date/time settings restored"
        );

        check(
            statistics,
            !config.sensors.ambientLight.enabled &&
            config.sensors.ambientLight.failureThreshold == 4,
            "Ambient light settings restored"
        );

        check(
            statistics,
            !config.sensors.presence.enabled && config.sensors.presence.retryIntervalMs == 2000 &&
            config.sensors.presence.staleTimeoutMs == 5000 && config.sensors.presence.failureThreshold == 4,
            "Presence sensor settings restored"
        );

        check(
            statistics,
            config.display.brightness.mode ==
                BrightnessMode::Manual &&
            config.display.brightness.manualPercent == 100 &&
            config.display.brightness.automaticCorrectionPercent == 25,
            "Brightness settings restored"
        );

        check(
            statistics,
            config.display.brightness.curvePointCount == 4 &&
            config.display.brightness.curve[2].lux == 125.25f &&
            config.display.brightness.curve[2].brightnessPercent == 80 &&
            config.display.brightness.filter.riseTimeConstantMs == 1500 &&
            config.display.brightness.filter.fallTimeConstantMs == 6200 &&
            config.display.brightness.hysteresis.relativePercent == 7,
            "Brightness curve restored"
        );

        check(
            statistics,
            config.sensors.presence.inactiveMode == PresenceInactiveMode::Off &&
            config.sensors.presence.inactivityTimeoutMs == 180000 && config.sensors.presence.dimBrightnessPercent == 30,
            "Display presence settings restored"
        );

        check(
            statistics,
            config.display.sequence.entryCount == 6 &&
            config.display.views.date.mode == ViewMode::Manual &&
            strcmp(
                config.display.sequence.entries[3].id,
                "time"
            ) == 0,
            "Display sequence restored"
        );

        check(
            statistics,
            config.display.views.time.appearance.foregroundColor ==
                MatrixColor(10, 20, 30, 40) &&
            !config.display.use24HourFormat &&
            !config.display.views.time.blinkColon,
            "Time view settings restored"
        );

        check(
            statistics,
            config.display.dateFormat ==
                DateFormat::MonthDay &&
            config.display.views.date.appearance.foregroundColor ==
                MatrixColor(50, 60, 70, 80),
            "Date view settings restored"
        );

        check(
            statistics,
            config.display.temperatureUnit ==
                TemperatureUnit::Fahrenheit &&
            !config.display.views.indoor.showIcon &&
            config.display.views.indoor.appearance.foregroundColor ==
                MatrixColor(90, 100, 110, 120),
            "Indoor temperature settings restored"
        );

        check(
            statistics,
            !config.display.views.outdoor.showIcon &&
            config.display.views.outdoor.appearance.foregroundColor ==
                MatrixColor(130, 140, 150, 160),
            "Outdoor temperature settings restored"
        );

        check(
            statistics,
            strcmp(
                config.display.views.text.text,
                "TEST \"CLOCK\" \\ 23\xC2\xB0"
            ) == 0 &&
            config.display.views.text.appearance.presentation.scrollSpeed == 25 &&
            config.display.views.text.appearance.foregroundColor ==
                MatrixColor(170, 180, 190, 200),
            "Text view settings restored"
        );
    }

    // --------------------------------------------------
    // Heap measurements
    // --------------------------------------------------

    struct HeapSnapshot
    {
        uint32_t freeBytes;
        uint32_t minimumFreeBytes;
        uint32_t largestFreeBlock;
    };

    HeapSnapshot captureHeapSnapshot()
    {
        return
        {
            ESP.getFreeHeap(),
            ESP.getMinFreeHeap(),
            static_cast<uint32_t>(
                heap_caps_get_largest_free_block(
                    MALLOC_CAP_8BIT
                )
            )
        };
    }

    void printHeapSnapshot(
        const char* description,
        const HeapSnapshot& snapshot)
    {
        Serial.printf(
            "[HEAP] %-22s Free: %u, Min: %u, Largest: %u\r\n",
            description,
            static_cast<unsigned>(snapshot.freeBytes),
            static_cast<unsigned>(snapshot.minimumFreeBytes),
            static_cast<unsigned>(snapshot.largestFreeBlock)
        );
    }

    void printHeapDifference(
        const HeapSnapshot& before,
        const HeapSnapshot& after)
    {
        Serial.printf(
            "[HEAP] Free heap change: %+ld bytes\r\n",
            static_cast<long>(after.freeBytes) -
            static_cast<long>(before.freeBytes)
        );

        Serial.printf(
            "[HEAP] Largest block change: %+ld bytes\r\n",
            static_cast<long>(after.largestFreeBlock) -
            static_cast<long>(before.largestFreeBlock)
        );
    }

    // --------------------------------------------------
    // Prepare valid JSON with an optional mutation
    // --------------------------------------------------

    template <typename Mutator>
    bool prepareModifiedJson(
        TestFixture& fixture,
        Mutator mutate)
    {
        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        fixture.originalJson.clear();

        if (!ConfigurationSerializer::serialize(
                fixture.source,
                fixture.originalJson,
                false))
        {
            return false;
        }

        JsonDocument document;

        if (deserializeJson(
                document,
                fixture.originalJson.content()))
        {
            return false;
        }

        mutate(document);

        if (document.overflowed())
        {
            return false;
        }

        fixture.originalJson.clear();

        const size_t expectedBytes =
            measureJson(document);

        const size_t writtenBytes =
            serializeJson(
                document,
                fixture.originalJson
            );

        fixture.originalJson.rewind();

        return writtenBytes == expectedBytes;
    }

    // --------------------------------------------------
    // Embedded null character
    // --------------------------------------------------

    void testEmbeddedNull(
        TestFixture& fixture,
        TestStatistics& statistics)
    {
        const bool prepared =
            prepareModifiedJson(
                fixture,
                [](JsonDocument& doc)
                {
                    const char value[] =
                    {
                        'A', 'B', '\0', 'C', 'D', '\0'
                    };

                    doc["device"]["name"] =
                        JsonString(value, 5);
                }
            );

        if (!prepared)
        {
            check(
                statistics,
                false,
                "Embedded null fixture creation succeeds"
            );

            return;
        }

        // Verify that the fixture really contains an
        // escaped null character rather than "AB".

        const bool containsNull =
            fixture.originalJson.content().indexOf(
                "\\u0000"
            ) >= 0;

        check(
            statistics,
            containsNull,
            "JSON contains embedded null character"
        );

        if (!containsNull)
        {
            return;
        }

        testRejectedJson(
            fixture,
            statistics,
            "Embedded null in device name",
            ValidationErrorCode::InvalidString,
            "device.name"
        );
    }

    // --------------------------------------------------
    // Case-insensitive hexadecimal colors
    // --------------------------------------------------

    void testNamedColors(TestFixture& fixture, const ViewRegistry& registry, TestStatistics& statistics)
    {
        check(statistics, ConfigurationColorTest::run(), "Named RGBW palette and formatting");
        testModifiedJson(fixture, statistics, "Unknown view duration policy",
            [](JsonDocument& doc) { doc["display"]["views"]["time"]["durationPolicy"] = "loop"; },
            ValidationErrorCode::InvalidEnumValue, "display.views.time.durationPolicy");

        testModifiedJson(fixture, statistics, "Unknown color name",
            [](JsonDocument& doc)
            {
                doc["display"]["views"]["time"]["appearance"]["foreground"]["color"] = "ultrared";
            },
            ValidationErrorCode::InvalidValue, "display.views.time.appearance.foreground.color");

        for (auto profile : {ConfigurationProfile::Production, ConfigurationProfile::Wokwi})
        {
            ConfigurationDefaults::apply(fixture.restored, profile);
            fixture.originalJson.clear();
            if (!ConfigurationSerializer::serialize(fixture.restored, fixture.originalJson, false))
            {
                check(statistics, false, "Serialize compiled factory colors");
                continue;
            }
            fixture.restoredJson.clear();
            check(statistics,
                  ConfigurationSerializer::deserialize(fixture.originalJson, fixture.restored, fixture.validation) &&
                  ConfigurationValidator::validate(fixture.restored, registry, fixture.validation) &&
                  ConfigurationSerializer::serialize(fixture.restored, fixture.restoredJson, false) &&
                  fixture.originalJson.content() == fixture.restoredJson.content(),
                  "Factory colors survive the named and hexadecimal round-trip");
        }

        if (!prepareModifiedJson(fixture, [](JsonDocument& doc)
            {
                doc["display"]["views"]["time"]["appearance"]["foreground"]["color"] = "RGBWhite";
                doc["display"]["views"]["date"]["appearance"]["background"]["solid"]["color"] = "#ABCDEF12";
                doc["display"]["overlays"]["settings"]["appearance"]["backgroundColor"] = "AqUa";
                doc["display"]["overlays"]["settings"]["editingForegroundColor"] = "FuChSiA";
                doc["display"]["overlays"]["brightness"]["appearance"]["foregroundColor"] = "WhItE";
            }))
        {
            check(statistics, false, "Prepare mixed named and hexadecimal JSON");
            return;
        }
        const bool accepted = ConfigurationSerializer::deserialize(
            fixture.originalJson, fixture.restored, fixture.validation);
        check(statistics, accepted &&
              fixture.restored.display.views.time.appearance.foregroundColor == MatrixColors::RGBWhite &&
              fixture.restored.display.views.date.appearance.backgroundColor == MatrixColor(0xAB, 0xCD, 0xEF, 0x12) &&
              fixture.restored.display.overlays.settings.appearance.backgroundColor == MatrixColors::Cyan &&
              fixture.restored.display.overlays.settings.editingForegroundColor == MatrixColors::Magenta &&
              fixture.restored.display.overlays.brightness.appearance.foregroundColor == MatrixColors::White,
              "Mixed JSON uses the same color parser across views, menu and overlay");
        if (!accepted)
            return;

        fixture.originalJson.clear();
        JsonDocument canonical;
        check(statistics, ConfigurationSerializer::serialize(fixture.restored, fixture.originalJson, false) &&
              !deserializeJson(canonical, fixture.originalJson.content()) &&
              canonical["display"]["overlays"]["settings"]["appearance"]["backgroundColor"] == "cyan" &&
              canonical["display"]["overlays"]["settings"]["editingForegroundColor"] == "magenta" &&
              canonical["display"]["views"]["date"]["appearance"]["background"]["solid"]["color"] == "#ABCDEF12",
              "JSON emits canonical names and uppercase unnamed colors");
    }

    void testColorCase(
        TestFixture& fixture,
        const ViewRegistry& registry,
        TestStatistics& statistics)
    {
        Serial.println();
        Serial.println(
            "[TEST] Lowercase and mixed-case RGBW colors"
        );

        const bool prepared =
            prepareModifiedJson(
                fixture,
                [](JsonDocument& doc)
                {
                    doc["display"]["views"]["time"]["appearance"]["foreground"]["color"] =
                        "#abcdef12";

                    doc["display"]["views"]["date"]["appearance"]["foreground"]["color"] =
                        "#AbCdEf12";
                }
            );

        check(
            statistics,
            prepared,
            "Color test fixture created"
        );

        if (!prepared)
        {
            return;
        }

        const bool accepted =
            ConfigurationSerializer::deserialize(
                fixture.originalJson,
                fixture.restored,
                fixture.validation
            );

        check(
            statistics,
            accepted,
            "Lowercase and mixed-case colors accepted"
        );

        if (!accepted)
        {
            printValidationErrors(
                fixture.validation
            );

            return;
        }

        const MatrixColor expected(
            0xAB,
            0xCD,
            0xEF,
            0x12
        );

        check(
            statistics,
            fixture.restored.display.views.time.appearance.foregroundColor ==
                expected,
            "Lowercase RGBW channels restored"
        );

        check(
            statistics,
            fixture.restored.display.views.date.appearance.foregroundColor ==
                expected,
            "Mixed-case RGBW channels restored"
        );

        check(
            statistics,
            ConfigurationValidator::validate(
                fixture.restored,
                registry,
                fixture.validation
            ),
            "Restored configuration is valid"
        );

        fixture.restoredJson.clear();

        const bool serialized =
            ConfigurationSerializer::serialize(
                fixture.restored,
                fixture.restoredJson,
                false
            );

        check(
            statistics,
            serialized &&
            fixture.restoredJson.content().indexOf(
                "#ABCDEF12"
            ) >= 0 &&
            fixture.restoredJson.content().indexOf(
                "#abcdef12"
            ) < 0 &&
            fixture.restoredJson.content().indexOf(
                "#AbCdEf12"
            ) < 0,
            "Colors normalized to uppercase"
        );
    }

    // --------------------------------------------------
    // Accepted trailing whitespace
    // --------------------------------------------------

    void testTrailingWhitespace(
        TestFixture& fixture,
        const ViewRegistry& registry,
        TestStatistics& statistics)
    {
        Serial.println();
        Serial.println(
            "[TEST] Trailing JSON whitespace"
        );

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        fixture.originalJson.clear();

        const bool serialized =
            ConfigurationSerializer::serialize(
                fixture.source,
                fixture.originalJson,
                false
            );

        check(
            statistics,
            serialized,
            "Base JSON serialized"
        );

        if (!serialized)
        {
            return;
        }

        const char* whitespace =
            " \t\r\n \r\n";

        const size_t length =
            strlen(whitespace);

        const bool appended =
            fixture.originalJson.write(
                reinterpret_cast<const uint8_t*>(
                    whitespace
                ),
                length
            ) == length;

        check(
            statistics,
            appended,
            "Trailing whitespace appended"
        );

        if (!appended)
        {
            return;
        }

        fixture.originalJson.rewind();

        const bool accepted =
            ConfigurationSerializer::deserialize(
                fixture.originalJson,
                fixture.restored,
                fixture.validation
            );

        check(
            statistics,
            accepted,
            "Trailing whitespace accepted"
        );

        if (!accepted)
        {
            printValidationErrors(
                fixture.validation
            );

            return;
        }

        check(
            statistics,
            ConfigurationValidator::validate(
                fixture.restored,
                registry,
                fixture.validation
            ),
            "Restored configuration is valid"
        );
    }

    // --------------------------------------------------
    // Multiple JSON documents
    // --------------------------------------------------

    void testMultipleDocuments(
        TestFixture& fixture,
        TestStatistics& statistics)
    {
        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        fixture.originalJson.clear();

        if (!ConfigurationSerializer::serialize(
                fixture.source,
                fixture.originalJson,
                false))
        {
            check(
                statistics,
                false,
                "First JSON document serialized"
            );

            return;
        }

        const char* secondDocument = "\r\n{}";

        const size_t length =
            strlen(secondDocument);

        if (fixture.originalJson.write(
                reinterpret_cast<const uint8_t*>(
                    secondDocument
                ),
                length
            ) != length)
        {
            check(
                statistics,
                false,
                "Second JSON document appended"
            );

            return;
        }

        testRejectedJson(
            fixture,
            statistics,
            "Multiple JSON documents",
            ValidationErrorCode::InvalidJson
        );
    }

    // --------------------------------------------------
    // Validation error reset
    // --------------------------------------------------

    void testValidationErrorReset(
        TestFixture& fixture,
        TestStatistics& statistics)
    {
        Serial.println();
        Serial.println(
            "[TEST] Validation error reset"
        );

        fixture.originalJson.clear();

        const char* invalidJson = "{}";

        if (fixture.originalJson.write(
                reinterpret_cast<const uint8_t*>(
                    invalidJson
                ),
                strlen(invalidJson)
            ) != strlen(invalidJson))
        {
            check(
                statistics,
                false,
                "Invalid JSON fixture created"
            );

            return;
        }

        fixture.originalJson.rewind();

        const bool invalidAccepted =
            ConfigurationSerializer::deserialize(
                fixture.originalJson,
                fixture.restored,
                fixture.validation
            );

        check(
            statistics,
            !invalidAccepted,
            "Invalid configuration rejected"
        );

        check(
            statistics,
            !fixture.validation.isValid() &&
            fixture.validation.errorCount() > 0,
            "Validation errors populated"
        );

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        fixture.originalJson.clear();

        const bool serialized =
            ConfigurationSerializer::serialize(
                fixture.source,
                fixture.originalJson,
                false
            );

        check(
            statistics,
            serialized,
            "Valid configuration serialized"
        );

        if (!serialized)
        {
            return;
        }

        fixture.originalJson.rewind();

        // Deliberately reuse the same ValidationResult
        // without calling clear().

        const bool accepted =
            ConfigurationSerializer::deserialize(
                fixture.originalJson,
                fixture.restored,
                fixture.validation
            );

        check(
            statistics,
            accepted,
            "Valid configuration accepted after failure"
        );

        check(
            statistics,
            fixture.validation.isValid() &&
            fixture.validation.errorCount() == 0 &&
            fixture.validation.totalErrorCount() == 0 &&
            !fixture.validation.isTruncated(),
            "Previous validation errors cleared"
        );
    }

    // --------------------------------------------------
    // Maximum-length view identifier
    // --------------------------------------------------

    void testMaximumViewIdentifier(
        TestFixture& fixture,
        TestStatistics& statistics)
    {
        Serial.println();
        Serial.println(
            "[TEST] Maximum-length view identifier"
        );

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        fillMaximumString(
            fixture.source.display.sequence.entries[0].id,
            'V'
        );

        fixture.originalJson.clear();

        const bool serialized =
            ConfigurationSerializer::serialize(
                fixture.source,
                fixture.originalJson,
                false
            );

        check(
            statistics,
            serialized,
            "Maximum-length identifier serialized"
        );

        if (!serialized)
        {
            return;
        }

        fixture.originalJson.rewind();

        const bool accepted =
            ConfigurationSerializer::deserialize(
                fixture.originalJson,
                fixture.restored,
                fixture.validation
            );

        check(
            statistics,
            accepted,
            "Maximum-length identifier deserialized"
        );

        if (!accepted)
        {
            printValidationErrors(
                fixture.validation
            );

            return;
        }

        check(
            statistics,
            strlen(
                fixture.restored.display.sequence.entries[0].id
            ) == ConfigurationLimits::MaxViewIdLength,
            "Maximum identifier length preserved"
        );

        check(
            statistics,
            strcmp(
                fixture.source.display.sequence.entries[0].id,
                fixture.restored.display.sequence.entries[0].id
            ) == 0,
            "Maximum identifier content preserved"
        );

        // Structural validation only. The synthetic
        // identifier is not registered in ViewRegistry.

        check(
            statistics,
            ConfigurationValidator::validate(
                fixture.restored,
                fixture.validation
            ),
            "Maximum-length identifier structurally valid"
        );
    }

    void testMemoryBufferDeserialization(
        TestFixture& fixture,
        TestStatistics& statistics)
    {
        using Code = ValidationErrorCode;

        Serial.printf(
            "\r\n[TEST] Memory-buffer deserialization\r\n"
        );

        // ----------------------------------------
        // Prepare a valid reference configuration.
        // ----------------------------------------

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        strcpy(
            fixture.source.device.name,
            "Memory Buffer Test"
        );

        fixture.source.display.brightness.manualPercent = 100;

        fixture.originalJson.clear();

        const bool serialized =
            ConfigurationSerializer::serialize(
                fixture.source,
                fixture.originalJson,
                false
            );

        check(
            statistics,
            serialized,
            "Reference configuration serialized"
        );

        if (!serialized)
        {
            return;
        }

        const String& json =
            fixture.originalJson.content();

        const size_t jsonSize = json.length();

        check(
            statistics,
            jsonSize > 0,
            "Reference JSON is not empty"
        );

        if (jsonSize == 0)
        {
            return;
        }

        // Allocate extra space for trailing-content tests.

        constexpr size_t ExtraCapacity = 32;

        const size_t bufferCapacity =
            jsonSize + ExtraCapacity;

        std::unique_ptr<uint8_t[]> buffer(
            new (std::nothrow) uint8_t[bufferCapacity]
        );

        check(
            statistics,
            buffer != nullptr,
            "Memory test buffer allocated"
        );

        if (!buffer)
        {
            return;
        }

        // ----------------------------------------
        // Local diagnostic helpers.
        // ----------------------------------------

        const auto prepareBuffer = [&]()
        {
            memset(
                buffer.get(),
                0xA5,
                bufferCapacity
            );

            memcpy(
                buffer.get(),
                json.c_str(),
                jsonSize
            );
        };

        const auto containsError =
            [&](Code expectedCode)
        {
            for (size_t i = 0;
                i < fixture.validation.errorCount();
                ++i)
            {
                const ValidationError* error =
                    fixture.validation.getError(i);

                if (error != nullptr &&
                    error->code == expectedCode)
                {
                    return true;
                }
            }

            return false;
        };

        const auto prepareDestination = [&]()
        {
            ConfigurationDefaults::apply(
                fixture.restored,
                ConfigurationProfile::Production
            );

            strcpy(
                fixture.restored.device.name,
                "MEMORY BUFFER SENTINEL"
            );

            fixture.restored.display.brightness.manualPercent = 42;
        };

        const auto testAccepted =
            [&](const char* description,
                const uint8_t* input,
                size_t inputSize)
        {
            Serial.printf(
                "\r\n[TEST] %s\r\n",
                description
            );

            prepareDestination();

            const bool accepted =
                ConfigurationSerializer::deserialize(
                    input,
                    inputSize,
                    fixture.restored,
                    fixture.validation
                );

            check(
                statistics,
                accepted,
                "Memory-buffer JSON accepted"
            );

            check(
                statistics,
                fixture.validation.isValid(),
                "No deserialization errors"
            );

            fixture.restoredJson.clear();

            const bool restoredSerialized =
                ConfigurationSerializer::serialize(
                    fixture.restored,
                    fixture.restoredJson,
                    false
                );

            check(
                statistics,
                restoredSerialized,
                "Restored configuration serialized"
            );

            check(
                statistics,
                restoredSerialized &&
                    fixture.restoredJson.content() == json,
                "Restored configuration matches source"
            );
        };

        const auto testRejected =
            [&](const char* description,
                const uint8_t* input,
                size_t inputSize,
                Code expectedCode)
        {
            Serial.printf(
                "\r\n[TEST] %s\r\n",
                description
            );

            prepareDestination();

            // Capture the complete destination before
            // attempting deserialization.

            fixture.restoredJson.clear();

            const bool snapshotCreated =
                ConfigurationSerializer::serialize(
                    fixture.restored,
                    fixture.restoredJson,
                    false
                );

            check(
                statistics,
                snapshotCreated,
                "Destination snapshot created"
            );

            if (!snapshotCreated)
            {
                return;
            }

            const String snapshot =
                fixture.restoredJson.content();

            check(
                statistics,
                snapshot.length() > 0 &&
                    snapshot == fixture.restoredJson.content(),
                "Destination snapshot captured"
            );

            const bool accepted =
                ConfigurationSerializer::deserialize(
                    input,
                    inputSize,
                    fixture.restored,
                    fixture.validation
                );

            check(
                statistics,
                !accepted,
                "Invalid memory-buffer JSON rejected"
            );

            check(
                statistics,
                !fixture.validation.isValid(),
                "Validation errors reported"
            );

            check(
                statistics,
                containsError(expectedCode),
                "Expected validation error reported"
            );

            // Serialize the destination again and compare
            // it with the complete pre-operation snapshot.

            fixture.restoredJson.clear();

            const bool destinationSerialized =
                ConfigurationSerializer::serialize(
                    fixture.restored,
                    fixture.restoredJson,
                    false
                );

            check(
                statistics,
                destinationSerialized &&
                    fixture.restoredJson.content() == snapshot,
                "Destination configuration unchanged"
            );
        };

        // ----------------------------------------
        // 1. Valid JSON without null terminator.
        // ----------------------------------------

        prepareBuffer();

        check(
            statistics,
            buffer[jsonSize] == 0xA5,
            "Reference JSON is not null-terminated"
        );

        testAccepted(
            "Valid non-null-terminated JSON",
            buffer.get(),
            jsonSize
        );

        // ----------------------------------------
        // 2. Null input pointer.
        // ----------------------------------------

        testRejected(
            "Null memory-buffer input",
            nullptr,
            jsonSize,
            Code::InvalidJson
        );

        // ----------------------------------------
        // 3. Zero-length input.
        // ----------------------------------------

        testRejected(
            "Zero-length memory-buffer input",
            buffer.get(),
            0,
            Code::InvalidJson
        );

        // ----------------------------------------
        // 4. Valid trailing whitespace.
        // ----------------------------------------

        prepareBuffer();

        constexpr char Whitespace[] =
            " \t\r\n";

        memcpy(
            buffer.get() + jsonSize,
            Whitespace,
            sizeof(Whitespace) - 1
        );

        testAccepted(
            "Memory-buffer trailing whitespace",
            buffer.get(),
            jsonSize + sizeof(Whitespace) - 1
        );

        // ----------------------------------------
        // 5. Unexpected trailing garbage.
        // ----------------------------------------

        prepareBuffer();

        constexpr char Garbage[] =
            "INVALID";

        memcpy(
            buffer.get() + jsonSize,
            Garbage,
            sizeof(Garbage) - 1
        );

        testRejected(
            "Memory-buffer trailing garbage",
            buffer.get(),
            jsonSize + sizeof(Garbage) - 1,
            Code::InvalidJson
        );

        // ----------------------------------------
        // 6. Multiple JSON documents.
        // ----------------------------------------

        prepareBuffer();

        constexpr char SecondDocument[] =
            "{}";

        memcpy(
            buffer.get() + jsonSize,
            SecondDocument,
            sizeof(SecondDocument) - 1
        );

        testRejected(
            "Memory-buffer multiple JSON documents",
            buffer.get(),
            jsonSize + sizeof(SecondDocument) - 1,
            Code::InvalidJson
        );

        // ----------------------------------------
        // 7. Truncated JSON document.
        // ----------------------------------------

        prepareBuffer();

        testRejected(
            "Memory-buffer truncated JSON",
            buffer.get(),
            jsonSize - 1,
            Code::InvalidJson
        );

        // ----------------------------------------
        // 8. Raw null byte after JSON.
        // ----------------------------------------

        prepareBuffer();

        buffer[jsonSize] = 0;

        testRejected(
            "Memory-buffer trailing raw null",
            buffer.get(),
            jsonSize + 1,
            Code::InvalidJson
        );

        // ----------------------------------------
        // 9. Unsupported schema version.
        // ----------------------------------------

        constexpr char UnsupportedSchema[] =
            "{\"schemaVersion\":65536}";

        testRejected(
            "Memory-buffer unsupported schema",
            reinterpret_cast<const uint8_t*>(
                UnsupportedSchema
            ),
            sizeof(UnsupportedSchema) - 1,
            Code::UnsupportedSchemaVersion
        );

        // ----------------------------------------
        // 10. Excessive JSON nesting.
        // ----------------------------------------

        constexpr char ExcessiveNesting[] =
            "{\"schemaVersion\":1,"
            "\"nested\":"
            "[[[[[[[[[[[[0]]]]]]]]]]]]}";

        testRejected(
            "Memory-buffer excessive nesting",
            reinterpret_cast<const uint8_t*>(
                ExcessiveNesting
            ),
            sizeof(ExcessiveNesting) - 1,
            Code::JsonNestingLimitExceeded
        );

        // ----------------------------------------
        // 11. Validation reset after failure.
        // ----------------------------------------

        check(
            statistics,
            !fixture.validation.isValid(),
            "Previous validation errors are present"
        );

        prepareBuffer();

        testAccepted(
            "Memory-buffer validation reset",
            buffer.get(),
            jsonSize
        );
    }    

    #if DIAGNOSTICS_LEVEL >= 2
    // --------------------------------------------------
    // Single round-trip without verbose diagnostics
    // --------------------------------------------------

    bool executeRoundTrip(
        TestFixture& fixture,
        const ViewRegistry& registry,
        bool pretty)
    {
        fixture.originalJson.clear();
        fixture.restoredJson.clear();

        if (!ConfigurationSerializer::serialize(
                fixture.source,
                fixture.originalJson,
                pretty))
        {
            return false;
        }

        fixture.originalJson.rewind();

        if (!ConfigurationSerializer::deserialize(
                fixture.originalJson,
                fixture.restored,
                fixture.validation))
        {
            return false;
        }

        if (!ConfigurationValidator::validate(
                fixture.restored,
                registry,
                fixture.validation))
        {
            return false;
        }

        if (!ConfigurationSerializer::serialize(
                fixture.restored,
                fixture.restoredJson,
                pretty))
        {
            return false;
        }

        return fixture.originalJson.content() ==
            fixture.restoredJson.content();
    }

    // --------------------------------------------------
    // Repeated round-trip and heap stability test
    // --------------------------------------------------

    void testRepeatedRoundTrips(
        TestFixture& fixture,
        const ViewRegistry& registry,
        TestStatistics& statistics)
    {
        constexpr size_t IterationCount = 100;
        constexpr size_t ReportInterval = 10;

        Serial.println();
        Serial.println(
            "[TEST] Repeated round-trips and heap stability"
        );

        applyMaximumConfiguration(
            fixture.source
        );

        // Warm up both serialization formats before
        // establishing the measurement baseline.

        const bool warmupPassed =
            executeRoundTrip(
                fixture,
                registry,
                true
            ) &&
            executeRoundTrip(
                fixture,
                registry,
                false
            );

        check(
            statistics,
            warmupPassed,
            "Round-trip warm-up succeeds"
        );

        if (!warmupPassed)
        {
            printValidationErrors(
                fixture.validation
            );

            return;
        }

        const HeapSnapshot before =
            captureHeapSnapshot();

        printHeapSnapshot(
            "Before iterations",
            before
        );

        size_t completed = 0;

        const uint32_t startMs = millis();

        for (size_t i = 0;
            i < IterationCount;
            ++i)
        {
            // Alternate pretty and compact JSON.

            const bool pretty = (i % 2) == 0;

            if (!executeRoundTrip(
                    fixture,
                    registry,
                    pretty))
            {
                Serial.printf(
                    "[FAIL] Round-trip iteration %u\r\n",
                    static_cast<unsigned>(i + 1)
                );

                printValidationErrors(
                    fixture.validation
                );

                break;
            }

            ++completed;

            if (completed % ReportInterval == 0)
            {
                char description[32];

                snprintf(
                    description,
                    sizeof(description),
                    "After iteration %u",
                    static_cast<unsigned>(completed)
                );

                printHeapSnapshot(
                    description,
                    captureHeapSnapshot()
                );
            }

            // Allow other FreeRTOS tasks to run.

            vTaskDelay(1);
        }

        const uint32_t elapsedMs =
            millis() - startMs;

        const HeapSnapshot after =
            captureHeapSnapshot();

        printHeapSnapshot(
            "After iterations",
            after
        );

        printHeapDifference(
            before,
            after
        );

        Serial.printf(
            "[TEST] Completed: %u/%u iterations\r\n",
            static_cast<unsigned>(completed),
            static_cast<unsigned>(IterationCount)
        );

        Serial.printf(
            "[TEST] Elapsed: %u ms\r\n",
            static_cast<unsigned>(elapsedMs)
        );

        if (completed > 0)
        {
            Serial.printf(
                "[TEST] Average: %.2f ms per iteration\r\n",
                static_cast<double>(elapsedMs) /
                static_cast<double>(completed)
            );
        }

        check(
            statistics,
            completed == IterationCount,
            "All repeated round-trips succeed"
        );

        // Heap statistics are deliberately reported
        // rather than subjected to arbitrary thresholds.
        // System allocations may affect these values.
    }


    #endif

} // namespace

// --------------------------------------------------
// Public diagnostic interface
// --------------------------------------------------

Diagnostics::Result ConfigurationSerializerTest::run(
    const ViewRegistry& registry)
{
    TestStatistics statistics;

#if DIAGNOSTICS_LEVEL >= 2
    const HeapSnapshot heapBefore =
        captureHeapSnapshot();

    printHeapSnapshot(
        "Before test suite",
        heapBefore
    );

#endif

    // Allocate the fixture temporarily on the heap.

    std::unique_ptr<TestFixture> fixture(
        new (std::nothrow) TestFixture{}
    );

    if (!fixture || !fixture->isReady())
    {
        Serial.println(
            "[FAIL] Unable to allocate serializer test fixture"
        );

        return Diagnostics::Result::Incomplete;
    }

    // --------------------------------------------------
    // Production factory defaults
    // --------------------------------------------------

    ConfigurationDefaults::apply(
        fixture->source,
        ConfigurationProfile::Production
    );

    testRoundTrip(
        *fixture,
        registry,
        statistics,
        "Production defaults",
        true
    );

    testRoundTrip(
        *fixture,
        registry,
        statistics,
        "Production defaults",
        false
    );

    // --------------------------------------------------
    // Wokwi factory defaults
    // --------------------------------------------------

    ConfigurationDefaults::apply(
        fixture->source,
        ConfigurationProfile::Wokwi
    );

    testRoundTrip(
        *fixture,
        registry,
        statistics,
        "Wokwi defaults",
        true
    );

    testRoundTrip(
        *fixture,
        registry,
        statistics,
        "Wokwi defaults",
        false
    );

    // --------------------------------------------------
    // Custom configuration
    // --------------------------------------------------

    ConfigurationDefaults::apply(
        fixture->source,
        ConfigurationProfile::Production
    );

    applyCustomConfiguration(
        fixture->source
    );

    testRoundTrip(
        *fixture,
        registry,
        statistics,
        "Custom configuration",
        true
    );

    testRoundTrip(
        *fixture,
        registry,
        statistics,
        "Custom configuration",
        false
    );


    // --------------------------------------------------
#if DIAGNOSTICS_LEVEL >= 2
    // Maximum-capacity round-trip tests
    // --------------------------------------------------

    applyMaximumConfiguration(
        fixture->source
    );

    testRoundTrip(
        *fixture,
        registry,
        statistics,
        "Maximum-capacity configuration",
        true
    );

    testRoundTrip(
        *fixture,
        registry,
        statistics,
        "Maximum-capacity configuration",
        false
    );

    // --------------------------------------------------
#endif

    // Negative and transactional tests
    // --------------------------------------------------

    testMalformedJson(
        *fixture,
        statistics
    );

    testManualViewSchema(*fixture, registry, statistics);

    testSchemaAndProperties(
        *fixture,
        statistics
    );

    testNamedColors(*fixture, registry, statistics);

#if DIAGNOSTICS_LEVEL >= 2
    testTypesAndNumbers(
        *fixture,
        statistics
    );

    testStringsEnumsAndColors(
        *fixture,
        statistics
    );

    testArrays(
        *fixture,
        statistics
    );

    testTrailingContent(
        *fixture,
        statistics
    );

#endif

    // --------------------------------------------------
    // Semantic separation
    // --------------------------------------------------

    testSemanticSeparation(
        *fixture,
        registry,
        statistics
    );

    // --------------------------------------------------
    // Independent field verification
    // --------------------------------------------------

#if DIAGNOSTICS_LEVEL >= 2
    testIndependentFields(
        *fixture,
        statistics
    );


    // --------------------------------------------------
    // Remaining serializer edge cases
    // --------------------------------------------------

    testEmbeddedNull(
        *fixture,
        statistics
    );

    testColorCase(
        *fixture,
        registry,
        statistics
    );

    testTrailingWhitespace(
        *fixture,
        registry,
        statistics
    );

    testMultipleDocuments(
        *fixture,
        statistics
    );

    testValidationErrorReset(
        *fixture,
        statistics
    );

    testMaximumViewIdentifier(
        *fixture,
        statistics
    );

    testMemoryBufferDeserialization(
        *fixture,
        statistics
    );    
    
#endif

#if DIAGNOSTICS_LEVEL >= 2

    // --------------------------------------------------
    // Repeated round-trip and memory stability
    // --------------------------------------------------

    testRepeatedRoundTrips(
        *fixture,
        registry,
        statistics
    );

    printHeapSnapshot("Before fixture release", captureHeapSnapshot());
    fixture.reset();
    const HeapSnapshot heapAfter = captureHeapSnapshot();
    printHeapSnapshot("After fixture release", heapAfter);
    printHeapDifference(heapBefore, heapAfter);
#endif

    return statistics.failed == 0 ? Diagnostics::Result::Passed : Diagnostics::Result::Failed;
}

#endif
