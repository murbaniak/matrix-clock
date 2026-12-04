#pragma once

#include <cstddef>

#include "ApplicationConfig.h"
#include "ValidationResult.h"

class ViewRegistry;

class ConfigurationValidator
{
public:
    static bool validate(
        const ApplicationConfig& config,
        ValidationResult& result
    );

    static bool validate(
    const ApplicationConfig& config,
    const ViewRegistry& viewRegistry,
    ValidationResult& result
);
private:
    ConfigurationValidator() = delete;

    static void validateSchemaVersion(
        const ApplicationConfig& config,
        ValidationResult& result
    );

    static void validateDevice(
        const DeviceConfig& config,
        ValidationResult& result
    );

    static void validateServices(
        const ServicesConfig& config,
        ValidationResult& result
    );

    static void validateWiFi(
        const WiFiConfig& config,
        ValidationResult& result
    );

    static void validateDateTime(
        const DateTimeConfig& config,
        ValidationResult& result
    );

    static void validateAmbientLight(
        const AmbientLightConfig& config,
        ValidationResult& result
    );

    static void validatePresence(
        const PresenceConfig& config,
        ValidationResult& result
    );

    static bool validateString(
        const char* value,
        size_t capacity,
        bool required,
        const char* path,
        ValidationResult& result
    );

    static void validatePositive(
        uint32_t value,
        const char* path,
        ValidationResult& result
    );

    static void validateDisplayBrightness(
        const BrightnessConfig& config,
        ValidationResult& result
    );

    static void validateBrightnessCurve(
        const BrightnessConfig& config,
        ValidationResult& result
    );

    static void validateDisplayPresence(
        const DisplayPresenceConfig& config,
        ValidationResult& result
    );    

    static void validateDisplaySequence(
        const DisplaySequenceConfig& config,
        ValidationResult& result
    );    

    static void validatePresentation(const ContentPresentationConfig& config, const char* path,
                                     ValidationResult& result);

    static void validateViews(
        const ViewsConfig& config,
        ValidationResult& result
    );

    static void validateDateView(
        const DateViewConfig& config,
        ValidationResult& result
    );

    static void validateTemperatureView(
        const TemperatureViewConfig& config,
        const char* path,
        ValidationResult& result
    );

    static void validateScrollingTextView(
        const ScrollingTextViewConfig& config,
        ValidationResult& result
    );

    static bool isValidUtf8(
        const char* value,
        size_t capacity
    );    

    static void validateDisplay(
        const DisplayConfig& config,
        ValidationResult& result
    );

    static void validateViewReferences(
        const DisplaySequenceConfig& config,
        const ViewRegistry& viewRegistry,
        ValidationResult& result
    );    

};