#pragma once

#include <cstddef>
#include <cstdint>

namespace ConfigurationLimits
{
    // Configuration schema
    constexpr uint16_t SchemaVersion = 24;
    constexpr uint32_t MaxBrightnessFilterTimeMs = 60000;
    constexpr size_t MaxLocationSearchTermLength = 63;
    constexpr size_t MaxLocationNameLength = 63;

    // Device
    constexpr size_t MaxDeviceNameLength = 63;

    // Wi-Fi
    constexpr size_t MaxSsidLength = 32;
    constexpr size_t MaxWiFiPasswordLength = 64;

    // Date and time
    constexpr size_t MaxTimezoneLength = 127;
    constexpr size_t MaxNtpServerLength = 253;
    constexpr size_t MaxNtpServers = 3;

    // Display brightness
    constexpr size_t MaxBrightnessCurvePoints = 16;

    // Text view
    constexpr size_t MaxTextLength = 255;

    // Display views and sequence
    constexpr size_t MaxRegisteredViews = 16;
    constexpr size_t MaxViewIdLength = 31;
    constexpr size_t LegacyDisplaySequenceEntries = 32;
    constexpr size_t MaxDisplaySequenceEntries = LegacyDisplaySequenceEntries + 2;

    // Configuration validation
    constexpr size_t MaxValidationErrors = 16;
    constexpr size_t MaxValidationPathLength = 95;
    constexpr size_t MaxValidationMessageLength = 127;

    constexpr size_t MaxConfigurationFileSize = 16 * 1024;

}
