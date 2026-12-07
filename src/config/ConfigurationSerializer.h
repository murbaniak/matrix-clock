
#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <stddef.h>
#include <stdint.h>

#include "ApplicationConfig.h"
#include "ValidationResult.h"

class ConfigurationSerializer
{
public:
    static bool serialize(
        const ApplicationConfig& config,
        Print& output,
        bool pretty = true
    );

    // Decode into disposable scratch. On failure it may contain partial values.
    static bool decodeDocument(JsonVariantConst document, ApplicationConfig& scratch, ValidationResult& result);

    // Storage already owns scratch and publishes it only after validation.
    static bool deserializeScratch(Stream& input, ApplicationConfig& scratch, ValidationResult& result,
                                   bool* migrated, uint16_t* sourceVersion);

    static bool buildDocument(const ApplicationConfig& config, JsonDocument& document);

    static bool deserialize(
        Stream& input,
        ApplicationConfig& config,
        ValidationResult& result
    );

    static bool deserialize(
        const uint8_t* input,
        size_t inputSize,
        ApplicationConfig& config,
        ValidationResult& result,
        bool* migrated = nullptr,
        uint16_t* sourceVersion = nullptr
    );

private:
    ConfigurationSerializer() = delete;
};
