#pragma once

#include <ArduinoJson.h>
#include <memory>
#include <freertos/FreeRTOS.h>
#include "LocationResolutionRequest.h"

#include <cstdint>

#include "ApplicationConfig.h"
#include "ConfigurationDefaults.h"
#include "ConfigurationUpdateResult.h"
#include "ValidationResult.h"
#include "WiFiCredentials.h"
#include "BrightnessSaveState.h"
#include "SettingsTransaction.h"
#include "ConfigurationExchange.h"
#include "ConfigurationStorage.h"

class ViewRegistry;
class CredentialStorage;
class FlashWriteGuard;

class ConfigurationManager
{
public:
    ConfigurationManager(
        ConfigurationStorage& configurationStorage,
        CredentialStorage& credentialStorage
    );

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
    bool copyDateTimeConfig(DateTimeConfig& config, uint32_t& revision) const;
    bool copyDisplayConfig(DisplayConfig& display, uint32_t& revision) const;
    bool copyAuxConfig(AuxButtonConfig& aux, uint32_t& generation) const;
    uint32_t auxGeneration() const;
    bool matchesAuxGeneration(uint32_t generation) const;
    // On success, savePending receives the pending flag from the same snapshot.
    bool copySnapshot(ConfigurationSnapshot& snapshot, bool* savePending = nullptr) const;
    struct PersistenceDiagnostics
    {
        ConfigurationPersistence status = ConfigurationPersistence::Saved;
        bool savePending = false;
        ConfigurationStorage::SaveStatistics statistics;
    };
    bool copyPersistenceDiagnostics(PersistenceDiagnostics& diagnostics) const;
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
        WiFiCredentials& credentials, bool* missing = nullptr
    ) const;

    ConfigurationUpdateResult replaceConfiguration(
        const ApplicationConfig& candidate,
        uint32_t expectedRevision,
        const ViewRegistry& viewRegistry,
        ValidationResult& result,
        const FlashWriteGuard* protection = nullptr
    );

    ConfigurationUpdateResult commitResolvedLocation(
        const LocationConfig& location, uint64_t generation, const ViewRegistry& registry
    );

    ConfigurationUpdateResult commitBrightness(
        const BrightnessChange& change, const ViewRegistry& registry,
        const FlashWriteGuard* protection = nullptr);

    EditableSettings editableSettings() const;
    ConfigurationUpdateResult applySetting(const SettingChange& change, uint64_t nowMs,
                                           const ViewRegistry& registry, uint8_t* appendedView = nullptr);
    bool settingsSavePending() const { return _settingsSave.pending(); }
    bool settingsSaveReady(uint64_t nowMs) const { return _settingsSave.ready(nowMs); }
    ConfigurationUpdateResult persistSettings(uint64_t nowMs, const ViewRegistry& registry,
                                              const BrightnessChange& brightness,
                                              const LocationConfig* resolved = nullptr,
                                               uint64_t lookupGeneration = 0,
                                               const FlashWriteGuard* protection = nullptr);

    ConfigurationUpdateResult flushForRestart(uint64_t nowMs, const ViewRegistry& registry,
                                              const BrightnessChange& brightness,
                                              const FlashWriteGuard& protection);
    ConfigurationUpdateResult factoryReset(const ViewRegistry& registry, ValidationResult& validation,
                                            bool prepareOnly = false,
                                            const FlashWriteGuard* protection = nullptr);
    LocationResolutionRequest locationResolutionRequest() const;
    // With durableGeneration, copy the full snapshot even at the same revision.
    // Zero means the current location has no confirmed durable coordinates.
    bool copyWeatherConfig(WeatherConfig& config, LocationResolutionRequest& request,
                           uint32_t& epoch, uint32_t& revision,
                           uint64_t* durableGeneration = nullptr) const;
    uint32_t weatherEpoch() const { return _weatherEpoch; }
    bool weatherEnabled() const { return _config.services.weather.enabled; }
    const BrightnessConfig& brightnessConfig() const { return _config.display.brightness; }
    AmbientLightConfig ambientLightConfig() const { return _config.sensors.ambientLight; }
    TemperatureSensorConfig temperatureSensorConfig() const { return _config.sensors.temperature; }
    PresenceConfig presenceConfig() const { return _config.sensors.presence; }
    bool resetLocked() const { return _resetLocked; }

    bool hasWiFiCredentials() const;

    ConfigurationUpdateResult replaceWiFiCredentials(
        const WiFiCredentials& candidate,
        uint32_t expectedRevision,
        const FlashWriteGuard* protection = nullptr
    );

    ConfigurationUpdateResult clearWiFiCredentials(
        uint32_t expectedRevision
    );

private:
    // Caller holds _snapshotLock.
    ConfigurationPersistence persistenceStatusLocked(bool pending) const;
    // Caller holds _snapshotLock.
    void replaceActiveConfigLocked(const ApplicationConfig& config);
    ConfigurationUpdateResult acceptSettings(const EditableSettings& values, const ServicesConfig& services,
        uint64_t nowMs, const ViewRegistry& registry, uint8_t& appendedViews,
        std::unique_ptr<ApplicationConfig> patchCandidate = {}, bool replaceSequence = false);
    void loadCredentials();
    ConfigurationUpdateResult checkUpdate(uint32_t expectedRevision) const;
    bool matchesResolution(const LocationConfig& location, uint64_t generation) const;
    uint64_t durableLocationGeneration() const;

    ConfigurationStorage* _configurationStorage = nullptr;
    CredentialStorage* _credentialStorage = nullptr;

    // Protect only snapshot-visible state and its publication. The loop is
    // the only writer, and never holds this lock across validation or I/O.
    mutable portMUX_TYPE _snapshotLock = portMUX_INITIALIZER_UNLOCKED;
    ApplicationConfig _config{};
    DisplayConfig _savedDisplay;
    LocationConfig _savedLocation;
    bool _sequenceReplacementPending = false;
    EditableSettings _savedSettings;
    ServicesConfig _savedServices;
    AuxButtonConfig _savedAux;
    WiFiConfig _startupWiFi;
    ConfigurationBootId _bootId{};
    ConfigurationRuntime _runtime = ConfigurationRuntime::NoLiveChange;
    bool _saveFailed = false;
    bool _hasPersistedConfig = false;
    bool _savedLocationKnown = false;
    uint8_t _pendingSequenceAppends = 0;
    DeferredSave _settingsSave;
    WiFiCredentials _wifiCredentials{};
    bool _wifiCredentialsMissing = false;

    uint32_t _revision = 0;
    uint32_t _auxGeneration = 0;
    uint64_t _locationGeneration = 1;
    uint32_t _weatherEpoch = 1;
    uint32_t _locationTimeoutMs = WeatherConfig{}.requestTimeoutMs;
    bool _initialized = false;
    bool _resetLocked = false;
    ConfigurationProfile _profile = ConfigurationProfile::Production;
};
