#pragma once

#include "DiagnosticsConfig.h"

#include <cstdint>

#include "ApplicationConfig.h"
#include "ConfigurationDefaults.h"
#include "ConfigurationUpdateResult.h"
#include "ValidationResult.h"
#include "WiFiCredentials.h"
#include "BrightnessSaveState.h"

class ViewRegistry;
class ConfigurationStorage;
class CredentialStorage;

class ConfigurationManager
{
public:
    ConfigurationManager(
        ConfigurationStorage& configurationStorage,
        CredentialStorage& credentialStorage
    );

#if DIAGNOSTICS_LEVEL >= 1
    ConfigurationManager() = default;
#endif

    ConfigurationManager(
        const ConfigurationManager&
    ) = delete;

    ConfigurationManager& operator=(
        const ConfigurationManager&
    ) = delete;

    bool begin(
        ConfigurationProfile profile,
        const ViewRegistry& viewRegistry,
        ValidationResult& result
    );

    bool isInitialized() const;

    uint32_t getRevision() const;

    bool getSnapshot(
        ApplicationConfig& config,
        uint32_t& revision
    ) const;

    bool getWiFiCredentials(
        WiFiCredentials& credentials
    ) const;

    ConfigurationUpdateResult replaceConfiguration(
        const ApplicationConfig& candidate,
        uint32_t expectedRevision,
        const ViewRegistry& viewRegistry,
        ValidationResult& result
    );

    ConfigurationUpdateResult commitResolvedLocation(
        const LocationConfig& location, uint32_t expectedRevision, const ViewRegistry& registry
    );

    ConfigurationUpdateResult commitBrightness(
        const BrightnessChange& change, const ViewRegistry& registry);

    bool hasWiFiCredentials() const;

    ConfigurationUpdateResult replaceWiFiCredentials(
        const WiFiCredentials& candidate,
        uint32_t expectedRevision
    );

    ConfigurationUpdateResult clearWiFiCredentials(
        uint32_t expectedRevision
    );

private:
    void loadCredentials();
    ConfigurationUpdateResult checkUpdate(uint32_t expectedRevision) const;

    ConfigurationStorage* _configurationStorage = nullptr;
    CredentialStorage* _credentialStorage = nullptr;

    ApplicationConfig _config{};
    WiFiCredentials _wifiCredentials{};

    uint32_t _revision = 0;
    bool _initialized = false;
};
