#pragma once

#include <ArduinoJson.h>
#include <memory>
#include <freertos/FreeRTOS.h>
#include "LocationResolutionRequest.h"

#include "DiagnosticsConfig.h"

#include <cstdint>

#include "ApplicationConfig.h"
#include "ConfigurationDefaults.h"
#include "ConfigurationUpdateResult.h"
#include "ValidationResult.h"
#include "WiFiCredentials.h"
#include "BrightnessSaveState.h"
#include "SettingsTransaction.h"
#include "ConfigurationExchange.h"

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

    // Called during startup, before the listener is enabled.
    void setBootId(const ConfigurationBootId& id) { _bootId = id; }
    ConfigurationUpdateResult applyMergePatch(JsonDocument& patch, const ConfigurationRevision& expected,
        uint64_t nowMs, const ViewRegistry& registry, uint8_t& appendedViews);
    bool copySnapshot(ConfigurationSnapshot& snapshot) const;
    ConfigurationUpdateResult applyEdit(const ConfigurationEdit& edit, const ConfigurationRevision& expected,
                                        uint64_t nowMs, const ViewRegistry& registry, uint8_t& appendedViews);
    void runtimeHandedOff()
    {
        portENTER_CRITICAL(&_snapshotLock);
        if (_runtime == ConfigurationRuntime::PendingHandoff)
            _runtime = ConfigurationRuntime::HandedOff;
        portEXIT_CRITICAL(&_snapshotLock);
    }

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
        const LocationConfig& location, uint64_t generation, const ViewRegistry& registry
    );

    ConfigurationUpdateResult commitBrightness(
        const BrightnessChange& change, const ViewRegistry& registry);

    EditableSettings editableSettings() const;
    ConfigurationUpdateResult applySetting(const SettingChange& change, uint64_t nowMs,
                                           const ViewRegistry& registry, uint8_t* appendedView = nullptr);
    bool settingsSaveReady(uint64_t nowMs) const { return _settingsSave.ready(nowMs); }
    ConfigurationUpdateResult persistSettings(uint64_t nowMs, const ViewRegistry& registry,
                                              const BrightnessChange& brightness);

    ConfigurationUpdateResult flushForRestart(uint64_t nowMs, const ViewRegistry& registry,
                                             const BrightnessChange& brightness);
    ConfigurationUpdateResult factoryReset(const ViewRegistry& registry, ValidationResult& validation,
                                           bool prepareOnly = false);
    LocationResolutionRequest locationResolutionRequest() const;
    const BrightnessConfig& brightnessConfig() const { return _config.display.brightness; }
    AmbientLightConfig ambientLightConfig() const { return _config.sensors.ambientLight; }
    TemperatureSensorConfig temperatureSensorConfig() const { return _config.sensors.temperature; }
    PresenceConfig presenceConfig() const { return _config.sensors.presence; }
    bool resetLocked() const { return _resetLocked; }

    bool hasWiFiCredentials() const;

    ConfigurationUpdateResult replaceWiFiCredentials(
        const WiFiCredentials& candidate,
        uint32_t expectedRevision
    );

    ConfigurationUpdateResult clearWiFiCredentials(
        uint32_t expectedRevision
    );

private:
    ConfigurationUpdateResult acceptSettings(const EditableSettings& values, const ServicesConfig& services,
        uint64_t nowMs, const ViewRegistry& registry, uint8_t& appendedViews,
        std::unique_ptr<ApplicationConfig> patchCandidate = {});
    void loadCredentials();
    ConfigurationUpdateResult checkUpdate(uint32_t expectedRevision) const;

    ConfigurationStorage* _configurationStorage = nullptr;
    CredentialStorage* _credentialStorage = nullptr;

    // Protect only snapshot-visible state and its publication. The loop is
    // the only writer, and never holds this lock across validation or I/O.
    mutable portMUX_TYPE _snapshotLock = portMUX_INITIALIZER_UNLOCKED;
    ApplicationConfig _config{};
    struct ScrollingContent
    {
        char text[ConfigurationLimits::MaxScrollingTextLength + 1]{};
        MatrixColor color{};
        static ScrollingContent from(const ApplicationConfig& config);
        bool matches(const ApplicationConfig& config) const;
        void apply(ApplicationConfig& config) const;
    };
    ScrollingContent _savedScrolling, _startupScrolling;
    uint8_t _savedManualPercent = 0;
    EditableSettings _savedSettings;
    ServicesConfig _savedServices;
    ServicesConfig _startupServices;
    ConfigurationBootId _bootId{};
    ConfigurationRuntime _runtime = ConfigurationRuntime::NoLiveChange;
    bool _saveFailed = false;
    bool _hasPersistedConfig = false;
    uint8_t _pendingSequenceAppends = 0;
    DeferredSave _settingsSave;
    WiFiCredentials _wifiCredentials{};

    uint32_t _revision = 0;
    uint64_t _locationGeneration = 1;
    uint32_t _locationTimeoutMs = WeatherConfig{}.requestTimeoutMs;
    bool _initialized = false;
    bool _resetLocked = false;
    ConfigurationProfile _profile = ConfigurationProfile::Production;
};
