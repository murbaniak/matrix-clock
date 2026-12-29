#include "../diagnostics/StartupHeapTrace.h"
#include "ConfigurationSerializer.h"
#include <Arduino.h>
#include <cstring>
#include <limits>
#include <memory>
#include <new>

#include "ConfigurationManager.h"
#include "ConfigurationValidator.h"
#include "ConfigurationStorage.h"
#include "CredentialStorage.h"

namespace
{
    bool sameWiFi(const WiFiConfig& x, const WiFiConfig& y)
    {
        return x.enabled == y.enabled &&
               x.connectionTimeoutMs == y.connectionTimeoutMs &&
               x.reconnectDelayMs == y.reconnectDelayMs && x.pollIntervalMs == y.pollIntervalMs;
    }

    bool sameServices(const ServicesConfig& a, const ServicesConfig& b)
    {
        if (!sameWiFi(a.wifi, b.wifi))
            return false;
        if (std::strcmp(a.dateTime.timezone, b.dateTime.timezone) ||
            a.dateTime.syncIntervalMs != b.dateTime.syncIntervalMs)
            return false;
        for (size_t i = 0; i < ConfigurationLimits::MaxNtpServers; ++i)
            if (std::strcmp(a.dateTime.ntpServers[i], b.dateTime.ntpServers[i]))
                return false;
        const auto& u = a.weather;
        const auto& v = b.weather;
        return u.enabled == v.enabled && u.provider == v.provider && u.updateIntervalMs == v.updateIntervalMs &&
               u.retryIntervalMs == v.retryIntervalMs && u.requestTimeoutMs == v.requestTimeoutMs &&
               u.staleTimeoutMs == v.staleTimeoutMs;
    }
    bool sameAuxAssignment(const AuxActionAssignment& a, const AuxActionAssignment& b)
    {
        return a.action == b.action && std::strncmp(a.viewId, b.viewId, sizeof(a.viewId)) == 0;
    }

    bool sameAux(const AuxButtonConfig& a, const AuxButtonConfig& b)
    {
        return sameAuxAssignment(a.shortPress, b.shortPress) &&
               sameAuxAssignment(a.longPress, b.longPress) &&
               sameAuxAssignment(a.doublePress, b.doublePress);
    }

    bool sameDuration(const ViewDurationConfig& a, const ViewDurationConfig& b)
    {
        return a.policy == b.policy && a.minimumDurationMs == b.minimumDurationMs &&
               a.maximumDurationMs == b.maximumDurationMs;
    }

    bool sameViewPresentation(const ViewsConfig& a, const ViewsConfig& b)
    {
        return a.time.appearance == b.time.appearance && sameDuration(a.time.duration, b.time.duration) &&
               a.date.appearance == b.date.appearance && sameDuration(a.date.duration, b.date.duration) &&
               a.indoor.appearance == b.indoor.appearance && sameDuration(a.indoor.duration, b.indoor.duration) &&
               a.indoor.showIcon == b.indoor.showIcon && a.indoor.foreground == b.indoor.foreground &&
               a.outdoor.appearance == b.outdoor.appearance && sameDuration(a.outdoor.duration, b.outdoor.duration) &&
               a.outdoor.showIcon == b.outdoor.showIcon && a.outdoor.foreground == b.outdoor.foreground &&
               a.humidity.appearance == b.humidity.appearance && sameDuration(a.humidity.duration, b.humidity.duration) &&
               a.pressure.appearance == b.pressure.appearance && sameDuration(a.pressure.duration, b.pressure.duration) &&
               a.text.appearance == b.text.appearance && sameDuration(a.text.duration, b.text.duration) &&
               std::strcmp(a.text.text, b.text.text) == 0 &&
               a.copyright.appearance == b.copyright.appearance &&
               std::strcmp(a.copyright.text, b.copyright.text) == 0 &&
               sameDuration(a.copyright.duration, b.copyright.duration);
    }

    void restoreStartupViews(ViewsConfig& target, const ViewsConfig& saved)
    {
        const auto modes = target.modes();
        const bool blink = target.time.blinkColon;
        target = saved;
        target.setModes(modes);
        target.time.blinkColon = blink;
    }

    bool sameOverlays(const DisplayOverlaysConfig& a, const DisplayOverlaysConfig& b)
    {
        return a.brightness.appearance == b.brightness.appearance &&
               a.brightness.durationMs == b.brightness.durationMs &&
               a.settings.appearance == b.settings.appearance &&
               a.settings.inactivityTimeoutMs == b.settings.inactivityTimeoutMs &&
               a.settings.editingForegroundColor == b.settings.editingForegroundColor;
    }

    bool sameSequence(const DisplaySequenceConfig& a, const DisplaySequenceConfig& b)
    {
        if (a.entryCount != b.entryCount)
            return false;
        for (size_t i = 0; i < a.entryCount; ++i)
            if (std::strcmp(a.entries[i].id, b.entries[i].id) ||
                a.entries[i].durationMs != b.entries[i].durationMs)
                return false;
        return true;
    }

    bool sameLocationInputs(const LocationConfig& a, const LocationConfig& b)
    {
        return std::strcmp(a.countryCode, b.countryCode) == 0 &&
               std::strcmp(a.searchTerm, b.searchTerm) == 0;
    }

    bool sameLocation(const LocationConfig& a, const LocationConfig& b)
    {
        return sameLocationInputs(a, b) && std::strcmp(a.name, b.name) == 0 &&
               a.resolved == b.resolved && a.latitude == b.latitude && a.longitude == b.longitude;
    }

    void invalidateLocation(LocationConfig& location)
    {
        location.name[0] = '\0';
        location.latitude = location.longitude = 0;
        location.resolved = false;
    }

    bool hasSequenceEntry(const DisplaySequenceConfig& sequence, size_t view)
    {
        for (size_t i = 0; i < sequence.entryCount; ++i)
            if (std::strcmp(sequence.entries[i].id, NormalViewIds[view]) == 0)
                return true;
        return false;
    }

    void appendSequenceEntry(DisplaySequenceConfig& sequence, size_t view)
    {
        auto& entry = sequence.entries[sequence.entryCount++];
        std::strcpy(entry.id, NormalViewIds[view]);
        entry.durationMs = DisplaySequenceConfig::DefaultDurationsMs[view];
    }

}

ConfigurationManager::ConfigurationManager(
    ConfigurationStorage& configurationStorage,
    CredentialStorage& credentialStorage
)
    : _configurationStorage(&configurationStorage),
      _credentialStorage(&credentialStorage)
{
}

bool ConfigurationManager::begin(
    ConfigurationProfile profile,
    const ViewRegistry& viewRegistry,
    ValidationResult& result
)
{
    result.clear();

    if (_initialized)
    {
        result.addError(
            ValidationErrorCode::ConflictingValues,
            "configuration",
            "ConfigurationManager is already initialized"
        );

        return false;
    }

    if (profile != ConfigurationProfile::Production &&
        profile != ConfigurationProfile::Wokwi)
    {
        result.addError(
            ValidationErrorCode::InvalidEnumValue,
            "configuration.profile",
            "Unsupported configuration profile"
        );

        return false;
    }

    _profile = profile;
    if (_credentialStorage)
    {
        const auto marker = _credentialStorage->resetMarker();
        if (marker == ResetMarker::Unavailable)
        {
            Serial.println("[RESET] Cannot verify recovery marker; startup stopped");
            return false;
        }
        if (marker == ResetMarker::Pending)
        {
            Serial.println("[RESET] Completing interrupted factory reset");
            if (factoryReset(viewRegistry, result) != ConfigurationUpdateResult::Success)
                return false;
        }
    }

    bool configurationLoaded = false;
    bool firstBoot = false;
    bool migrated = false;
    uint16_t sourceVersion = 0;

    if (_configurationStorage != nullptr)
    {
        STARTUP_HEAP_POINT("configuration.load.before");
        const auto storageResult =
            _configurationStorage->loadConfiguration(
                _config,
                viewRegistry,
                result, &migrated, &sourceVersion
            );

        STARTUP_HEAP_POINT("configuration.load.returned");
        configurationLoaded =
            storageResult ==
            ConfigurationStorageResult::Success;

        firstBoot =
            storageResult ==
            ConfigurationStorageResult::FileNotFound;

        _hasPersistedConfig = configurationLoaded;
    if (!configurationLoaded)
        {
            Serial.printf(
                "[CONFIG] Persistent configuration "
                "unavailable, result: %u\r\n",
                static_cast<unsigned>(storageResult)
            );
        }
    }

    if (!configurationLoaded)
    {
        ConfigurationDefaults::apply(
            _config,
            profile
        );

        if (!ConfigurationValidator::validate(
                _config,
                viewRegistry,
                result))
        {
            return false;
        }

        Serial.println(
            "[CONFIG] Using compiled defaults"
        );

        if (firstBoot)
        {
            const auto storageResult =
                _configurationStorage->saveConfiguration(
                    _config,
                    viewRegistry,
                    result
                );

            _hasPersistedConfig = storageResult == ConfigurationStorageResult::Success;
            if (_hasPersistedConfig)
            {
                Serial.println(
                    "[CONFIG] Default configuration persisted"
                );
            }
            else
            {
                Serial.printf(
                    "[CONFIG] Failed to persist defaults, "
                    "result: %u\r\n",
                    static_cast<unsigned>(storageResult)
                );
            }
        }
    }
    else
    {
        Serial.println(
            "[CONFIG] Persistent configuration loaded"
        );

        if (migrated)
        {
            // Earlier schemas had no active presence inactivity policy.
            if (sourceVersion < 13)
                _config.sensors.presence.inactivityTimeoutMs =
                    ConfigurationDefaults::presenceInactivityTimeoutMs(profile);
            const auto saved = _configurationStorage->saveConfiguration(
                _config, viewRegistry, result);
            _hasPersistedConfig = saved == ConfigurationStorageResult::Success;
            if (_hasPersistedConfig)
            {
                Serial.println("[CONFIG] Legacy schema migrated and persisted");
            }
            else
            {
                Serial.printf("[CONFIG] Legacy schema migrated in memory, save failed (%u)\r\n",
                              static_cast<unsigned>(saved));
            }
        }
    }

    STARTUP_HEAP_POINT("credentials.load.before");
    loadCredentials();
    STARTUP_HEAP_POINT("credentials.load.after");

    result.clear();

    _savedSettings = EditableSettings::from(_config);
    _savedServices = _config.services;
    _savedAux = _config.aux;
    _startupWiFi = _config.services.wifi;
    _savedDisplay = _config.display;
    _savedLocation = _config.device.location;
    _savedLocationKnown = _hasPersistedConfig;
    _locationTimeoutMs = _config.services.weather.requestTimeoutMs;
    _saveFailed = !_hasPersistedConfig;
    portENTER_CRITICAL(&_snapshotLock);
    _revision = 1;
    _auxGeneration = 1;
    _initialized = true;
    portEXIT_CRITICAL(&_snapshotLock);

    return true;
}

void ConfigurationManager::loadCredentials()
{
    _wifiCredentials = WiFiCredentials{};
    _wifiCredentialsMissing = false;

    if (_credentialStorage == nullptr)
    {
        return;
    }

    WiFiCredentials storedCredentials{};

    const auto credentialResult =
        _credentialStorage->loadWiFiCredentials(
            storedCredentials
        );

    if (credentialResult ==
        CredentialStorageResult::Success)
    {
        _wifiCredentials = storedCredentials;

        Serial.println(
            "[CONFIG] Wi-Fi credentials loaded"
        );

        return;
    }

    if (credentialResult ==
        CredentialStorageResult::CredentialsNotFound)
    {
        _wifiCredentialsMissing = true;
        Serial.println(
            "[CONFIG] No stored Wi-Fi credentials"
        );
    }
    else
    {
        Serial.printf(
            "[CONFIG] Wi-Fi credentials unavailable, "
            "result: %u\r\n",
            static_cast<unsigned>(credentialResult)
        );
    }
}

bool ConfigurationManager::isInitialized() const
{
    return _initialized;
}

uint32_t ConfigurationManager::getRevision() const
{
    return _revision;
}

bool ConfigurationManager::getSnapshot(
    ApplicationConfig& config,
    uint32_t& revision
) const
{
    if (!_initialized)
    {
        return false;
    }

    config = _config;
    revision = _revision;

    return true;
}

bool ConfigurationManager::copyDisplayConfig(DisplayConfig& display, uint32_t& revision) const
{
    portENTER_CRITICAL(&_snapshotLock);
    const bool changed = _initialized && !_resetLocked && _revision != revision;
    if (changed)
    {
        display = _config.display;
        revision = _revision;
    }
    portEXIT_CRITICAL(&_snapshotLock);
    return changed;
}

bool ConfigurationManager::copyAuxConfig(AuxButtonConfig& aux, uint32_t& generation) const
{
    portENTER_CRITICAL(&_snapshotLock);
    const bool ready = _initialized && !_resetLocked;
    if (ready)
    {
        aux = _config.aux;
        generation = _auxGeneration;
    }
    portEXIT_CRITICAL(&_snapshotLock);
    return ready;
}

uint32_t ConfigurationManager::auxGeneration() const
{
    portENTER_CRITICAL(&_snapshotLock);
    const auto generation = _auxGeneration;
    portEXIT_CRITICAL(&_snapshotLock);
    return generation;
}

bool ConfigurationManager::matchesAuxGeneration(uint32_t generation) const
{
    portENTER_CRITICAL(&_snapshotLock);
    const bool matches = _initialized && !_resetLocked && _auxGeneration == generation;
    portEXIT_CRITICAL(&_snapshotLock);
    return matches;
}

void ConfigurationManager::replaceActiveConfigLocked(const ApplicationConfig& config)
{
    if (_initialized && !sameAux(config.aux, _config.aux))
        ++_auxGeneration;
    _config = config;
}

bool ConfigurationManager::copyDateTimeConfig(DateTimeConfig& config, uint32_t& revision) const
{
    portENTER_CRITICAL(&_snapshotLock);
    const bool changed = _initialized && !_resetLocked && _revision != revision;
    if (changed)
    {
        config = _config.services.dateTime;
        revision = _revision;
    }
    portEXIT_CRITICAL(&_snapshotLock);
    return changed;
}

ConfigurationPersistence ConfigurationManager::persistenceStatusLocked(bool pending) const
{
    return _saveFailed ? ConfigurationPersistence::Failed :
        pending ? ConfigurationPersistence::Pending : ConfigurationPersistence::Saved;
}

bool ConfigurationManager::copySnapshot(ConfigurationSnapshot& snapshot, bool* savePending) const
{
    portENTER_CRITICAL(&_snapshotLock);
    const bool ready = _bootId != ConfigurationBootId{} && !_resetLocked && _initialized;
    if (ready)
    {
        snapshot.config = _config;
        snapshot.revision = {_bootId, _revision};
        const bool pending = _settingsSave.pending();
        snapshot.persistence = persistenceStatusLocked(pending);
        if (savePending)
            *savePending = pending;
        snapshot.runtime = _runtime;
        snapshot.restartRequired = !sameWiFi(_config.services.wifi, _startupWiFi);
    }
    portEXIT_CRITICAL(&_snapshotLock);
    return ready;
}

bool ConfigurationManager::copyPersistenceDiagnostics(PersistenceDiagnostics& diagnostics) const
{
    portENTER_CRITICAL(&_snapshotLock);
    const bool ready = _bootId != ConfigurationBootId{} && !_resetLocked && _initialized;
    if (ready)
    {
        diagnostics.savePending = _settingsSave.pending();
        diagnostics.status = persistenceStatusLocked(diagnostics.savePending);
    }
    portEXIT_CRITICAL(&_snapshotLock);

    if (!ready || !_configurationStorage)
        return false;
    diagnostics.statistics = _configurationStorage->saveStatistics();
    return true;
}

bool ConfigurationManager::getWiFiCredentials(
    WiFiCredentials& credentials, bool* missing
) const
{
    if (!_initialized)
    {
        return false;
    }

    credentials = _wifiCredentials;
    if (missing)
        *missing = _wifiCredentialsMissing;

    return true;
}

ConfigurationUpdateResult
ConfigurationManager::replaceConfiguration(
    const ApplicationConfig& requested,
    uint32_t expectedRevision,
    const ViewRegistry& viewRegistry,
    ValidationResult& result,
    const FlashWriteGuard* protection
)
{
    result.clear();

    if (_resetLocked)
        return ConfigurationUpdateResult::ResetPending;

    if (!_initialized)
    {
        return ConfigurationUpdateResult::NotInitialized;
    }

    if (expectedRevision != _revision)
    {
        return ConfigurationUpdateResult::RevisionConflict;
    }

    const auto& location = requested.device.location;
    const auto& current = _config.device.location;
    std::unique_ptr<ApplicationConfig> adjusted;
    if (!sameLocationInputs(location, current))
    {
        adjusted.reset(new (std::nothrow) ApplicationConfig(requested));
        if (!adjusted)
            return ConfigurationUpdateResult::PersistenceFailed;
        invalidateLocation(adjusted->device.location);
    }
    const auto& candidate = adjusted ? *adjusted : requested;

    if (!ConfigurationValidator::validate(
            candidate,
            viewRegistry,
            result))
    {
        return ConfigurationUpdateResult::ValidationFailed;
    }

    if (_revision ==
        std::numeric_limits<uint32_t>::max())
    {
        return ConfigurationUpdateResult::RevisionExhausted;
    }

    // An immediate transaction keeps previously deferred fields off flash unless
    // this transaction itself changes those fields.
    auto persisted = EditableSettings::from(candidate);
    std::unique_ptr<ApplicationConfig> saveCandidate;
    uint8_t pendingAppends = 0;
    const bool deferServices = _settingsSave.pending() && sameServices(candidate.services, _config.services) &&
                               !sameServices(_savedServices, candidate.services);
    const auto& display = candidate.display;
    const auto& activeDisplay = _config.display;
    const bool pending = _settingsSave.pending();
    const bool deferAux = pending && sameAux(candidate.aux, _config.aux) &&
                          !sameAux(candidate.aux, _savedAux);
    const bool deferViews = pending && sameViewPresentation(display.views, activeDisplay.views) &&
                            !sameViewPresentation(display.views, _savedDisplay.views);
    const bool deferAppearance = pending && display.appearance == activeDisplay.appearance &&
                                 !(display.appearance == _savedDisplay.appearance);
    const bool deferOverlays = pending && sameOverlays(display.overlays, activeDisplay.overlays) &&
                               !sameOverlays(display.overlays, _savedDisplay.overlays);
    const bool deferSequence = pending && _sequenceReplacementPending &&
                               sameSequence(display.sequence, activeDisplay.sequence);
    const bool deferCurve = pending && display.brightness.sameAutomaticPolicy(activeDisplay.brightness) &&
                            !display.brightness.sameAutomaticPolicy(_savedDisplay.brightness);
    const bool deferGamma = pending && display.brightness.gammaTenths == activeDisplay.brightness.gammaTenths &&
                             display.brightness.gammaTenths != _savedDisplay.brightness.gammaTenths;
    const bool deferLocation = pending && sameLocation(candidate.device.location, current) &&
                               !sameLocation(candidate.device.location, _savedLocation);
    const bool deferManual = pending && display.brightness.manualPercent == activeDisplay.brightness.manualPercent &&
                             _savedDisplay.brightness.manualPercent != display.brightness.manualPercent;
    const bool deferExtended = deferAux || deferViews || deferAppearance || deferOverlays ||
                               deferSequence || deferCurve || deferGamma || deferLocation;
    if (_settingsSave.pending())
    {
        const auto active = editableSettings();
        if (persisted.brightnessMode == active.brightnessMode)
            persisted.brightnessMode = _savedSettings.brightnessMode;
        if (persisted.manualViewTimeoutMs == active.manualViewTimeoutMs)
            persisted.manualViewTimeoutMs = _savedSettings.manualViewTimeoutMs;
        if (persisted.blinkColon == active.blinkColon)
            persisted.blinkColon = _savedSettings.blinkColon;
        if (persisted.use24HourFormat == active.use24HourFormat)
            persisted.use24HourFormat = _savedSettings.use24HourFormat;
        if (persisted.dateFormat == active.dateFormat)
            persisted.dateFormat = _savedSettings.dateFormat;
        if (persisted.presenceEnabled == active.presenceEnabled)
            persisted.presenceEnabled = _savedSettings.presenceEnabled;
        if (persisted.presenceInactivityTimeoutMs == active.presenceInactivityTimeoutMs)
            persisted.presenceInactivityTimeoutMs = _savedSettings.presenceInactivityTimeoutMs;
        if (persisted.presenceInactiveMode == active.presenceInactiveMode)
            persisted.presenceInactiveMode = _savedSettings.presenceInactiveMode;
        if (persisted.presenceDimBrightnessPercent == active.presenceDimBrightnessPercent)
            persisted.presenceDimBrightnessPercent = _savedSettings.presenceDimBrightnessPercent;
        if (persisted.ambientLightEnabled == active.ambientLightEnabled)
            persisted.ambientLightEnabled = _savedSettings.ambientLightEnabled;
        if (persisted.pressureUnit == active.pressureUnit)
            persisted.pressureUnit = _savedSettings.pressureUnit;
        if (persisted.temperatureUnit == active.temperatureUnit)
            persisted.temperatureUnit = _savedSettings.temperatureUnit;
        if (persisted.temperatureEnabled == active.temperatureEnabled)
            persisted.temperatureEnabled = _savedSettings.temperatureEnabled;
        const auto requested = persisted.viewModes;
        uint8_t deferAppends = 0;
        for (size_t i = 0; i < NormalViewCount; ++i)
        {
            if (requested[i] == active.viewModes[i])
            {
                persisted.viewModes[i] = _savedSettings.viewModes[i];
                if (!deferSequence && (_pendingSequenceAppends & (1U << i)))
                {
                    // An independently modified slot belongs to this replacement.
                    const auto& sequence = candidate.display.sequence;
                    size_t occurrences = 0;
                    bool originalDuration = false;
                    for (size_t j = 0; j < sequence.entryCount; ++j)
                    {
                        if (std::strcmp(sequence.entries[j].id, NormalViewIds[i]) != 0)
                            continue;
                        ++occurrences;
                        originalDuration = sequence.entries[j].durationMs ==
                                           DisplaySequenceConfig::DefaultDurationsMs[i];
                    }
                    if (occurrences == 1 && originalDuration)
                        deferAppends |= 1U << i;
                    else if (occurrences)
                        persisted.viewModes[i] = requested[i];
                }
            }
        }
        if (deferServices || deferExtended || deferManual || deferAppends || !(persisted == EditableSettings::from(candidate)))
        {
            saveCandidate.reset(new (std::nothrow) ApplicationConfig(candidate));
            if (!saveCandidate)
                return ConfigurationUpdateResult::PersistenceFailed;
            persisted.apply(*saveCandidate);
            if (deferServices)
                saveCandidate->services = _savedServices;
            if (deferAux)
                saveCandidate->aux = _savedAux;
            if (deferViews)
                restoreStartupViews(saveCandidate->display.views, _savedDisplay.views);
            if (deferAppearance)
                saveCandidate->display.appearance = _savedDisplay.appearance;
            if (deferOverlays)
                saveCandidate->display.overlays = _savedDisplay.overlays;
            if (deferCurve)
            {
                auto& brightness = saveCandidate->display.brightness;
                brightness.curvePointCount = _savedDisplay.brightness.curvePointCount;
                std::memcpy(brightness.curve, _savedDisplay.brightness.curve, sizeof(brightness.curve));
            }
            if (deferGamma)
                saveCandidate->display.brightness.gammaTenths = _savedDisplay.brightness.gammaTenths;
            if (deferLocation)
                saveCandidate->device.location = _savedLocation;
            if (deferManual)
                saveCandidate->display.brightness.manualPercent = _savedDisplay.brightness.manualPercent;
            if (deferSequence)
                saveCandidate->display.sequence = _savedDisplay.sequence;
            auto& sequence = saveCandidate->display.sequence;
            size_t write = 0;
            for (size_t read = 0; read < sequence.entryCount; ++read)
            {
                const auto index = normalViewIndex(sequence.entries[read].id);
                if (!(deferAppends & (1U << index)))
                    sequence.entries[write++] = sequence.entries[read];
            }
            sequence.entryCount = write;
        }
        pendingAppends = deferAppends;
    }

    if (_configurationStorage != nullptr)
    {
        const auto storageResult = _configurationStorage->saveConfiguration(
            saveCandidate ? *saveCandidate : candidate, viewRegistry, result, protection);
        if (storageResult != ConfigurationStorageResult::Success)
        {
            Serial.printf("[CONFIG] Configuration persistence failed, result: %u\r\n",
                          static_cast<unsigned>(storageResult));
            return ConfigurationUpdateResult::PersistenceFailed;
        }
    }

    // Commit only after successful persistence.

    const auto& nextLocation = candidate.device.location;
    portENTER_CRITICAL(&_snapshotLock);
    if (!sameLocationInputs(nextLocation, current) || _config.services.weather.enabled != candidate.services.weather.enabled)
        ++_weatherEpoch;
    if (!sameLocationInputs(nextLocation, current) || nextLocation.resolved != current.resolved ||
        nextLocation.latitude != current.latitude || nextLocation.longitude != current.longitude)
        ++_locationGeneration;
    _locationTimeoutMs = candidate.services.weather.requestTimeoutMs;
    replaceActiveConfigLocked(candidate);
    const auto& saved = saveCandidate ? *saveCandidate : candidate;
    _savedSettings = EditableSettings::from(saved);
    _savedServices = saved.services;
    _savedAux = saved.aux;
    _savedDisplay = saved.display;
    _savedLocation = saved.device.location;
    _savedLocationKnown = _configurationStorage != nullptr;
    _sequenceReplacementPending = deferSequence;
    _hasPersistedConfig = true;
    _pendingSequenceAppends = pendingAppends;
    if (!_pendingSequenceAppends && _savedSettings == editableSettings() && !deferServices && !deferExtended && !deferManual)
    {
        _settingsSave.clear();
        _saveFailed = false;
    }

    ++_revision;
    portEXIT_CRITICAL(&_snapshotLock);

    return ConfigurationUpdateResult::Success;
}
LocationResolutionRequest ConfigurationManager::locationResolutionRequest() const
{
    return {_config.device.location, _locationTimeoutMs, _locationGeneration};
}

bool ConfigurationManager::copyWeatherConfig(WeatherConfig& config, LocationResolutionRequest& request,
                                             uint32_t& epoch, uint32_t& revision,
                                             uint64_t* durableGeneration) const
{
    portENTER_CRITICAL(&_snapshotLock);
    const bool changed = _initialized && (durableGeneration || (!_resetLocked && revision != _revision));
    if (changed)
    {
        config = _config.services.weather;
        if (_resetLocked)
            config.enabled = false;
        request = locationResolutionRequest();
        epoch = _weatherEpoch;
        revision = _revision;
    }
    if (durableGeneration)
        *durableGeneration = durableLocationGeneration();
    portEXIT_CRITICAL(&_snapshotLock);
    return changed;
}

uint64_t ConfigurationManager::durableLocationGeneration() const
{
    const auto& location = _config.device.location;
    return _initialized && !_resetLocked && _savedLocationKnown &&
           location.resolved && sameLocation(location, _savedLocation) ? _locationGeneration : 0;
}

bool ConfigurationManager::matchesResolution(const LocationConfig& location, uint64_t generation) const
{
    const auto& current = _config.device.location;
    return generation == _locationGeneration && location.resolved &&
           sameLocationInputs(current, location) && (!current.resolved || sameLocation(current, location));
}

ConfigurationUpdateResult ConfigurationManager::commitResolvedLocation(
    const LocationConfig& location, uint64_t generation, const ViewRegistry& registry)
{
    const auto status = checkUpdate(_revision);
    if (status != ConfigurationUpdateResult::Success)
        return status;
    if (!matchesResolution(location, generation))
        return ConfigurationUpdateResult::RevisionConflict;
    if (durableLocationGeneration())
        return ConfigurationUpdateResult::Success;
    if (!_configurationStorage)
        return ConfigurationUpdateResult::PersistenceFailed;

    std::unique_ptr<ApplicationConfig> candidate(new (std::nothrow) ApplicationConfig(_config));
    std::unique_ptr<ValidationResult> validation(new (std::nothrow) ValidationResult{});
    if (!candidate || !validation)
        return ConfigurationUpdateResult::PersistenceFailed;

    candidate->device.location = location;
    return replaceConfiguration(*candidate, _revision, registry, *validation);
}

ConfigurationUpdateResult ConfigurationManager::commitBrightness(
    const BrightnessChange& change, const ViewRegistry& registry, const FlashWriteGuard* protection)
{
    const auto status = checkUpdate(_revision);
    if (status != ConfigurationUpdateResult::Success)
        return status;

    const auto& current = _config.display.brightness;
    const uint8_t manual = change.manualPercent ? change.manualPercent : current.manualPercent;
    const uint8_t automatic = change.automaticCorrectionPercent
        ? change.automaticCorrectionPercent : current.automaticCorrectionPercent;
    if (manual == current.manualPercent && automatic == current.automaticCorrectionPercent)
        return ConfigurationUpdateResult::Success;

    std::unique_ptr<ApplicationConfig> candidate(new (std::nothrow) ApplicationConfig(_config));
    std::unique_ptr<ValidationResult> validation(new (std::nothrow) ValidationResult{});
    if (!candidate || !validation)
        return ConfigurationUpdateResult::PersistenceFailed;

    candidate->display.brightness.manualPercent = manual;
    candidate->display.brightness.automaticCorrectionPercent = automatic;
    return replaceConfiguration(*candidate, _revision, registry, *validation, protection);
}

EditableSettings ConfigurationManager::editableSettings() const
{
    return EditableSettings::from(_config);
}

ConfigurationUpdateResult ConfigurationManager::applySetting(
    const SettingChange& change, uint64_t nowMs, const ViewRegistry& registry, uint8_t* appendedView)
{
    const auto status = checkUpdate(_revision);
    if (status != ConfigurationUpdateResult::Success)
        return status;

    auto values = editableSettings();
    if (values.get(change.property) != change.original)
        return ConfigurationUpdateResult::RevisionConflict;
    if (!values.set(change.property, change.proposed))
        return ConfigurationUpdateResult::ValidationFailed;
    uint8_t mask = 0;
    const auto result = acceptSettings(values, _config.services, nowMs, registry, mask);
    if (appendedView)
        for (uint8_t i = 0; i < NormalViewCount; ++i)
            if (mask & (1U << i))
                *appendedView = i;
    return result;
}

namespace
{
    // Authorization of writable paths only. Shape and values come from the
    // canonical serializer and the existing configuration decoder.
#define PRESENTATION_PATHS(root) \
    root ".alignment", root ".overflow", root ".scrollMode", root ".scrollSpeed", \
    root ".scrollStartDelayMs", root ".scrollEndDelayMs", root ".scrollGapPixels"
#define APPEARANCE_PATHS(root) \
    root ".appearance.foregroundColor", root ".appearance.backgroundColor", \
    root ".appearance.foregroundBrightness", root ".appearance.backgroundBrightness", \
    PRESENTATION_PATHS(root ".appearance")
#define LAYER_PATHS(root, flag) \
    root ".foreground." flag, root ".foreground.color", root ".foreground.brightness", \
    root ".background." flag, root ".background.type", root ".background.solid.color", \
    root ".background.solid.brightness", root ".background.animation.effect", \
    root ".background.animation.primaryColor", root ".background.animation.secondaryColor", \
    root ".background.animation.brightness", root ".background.animation.speed"
#define VIEW_PATHS(root) \
    root ".mode", root ".durationPolicy", root ".minimumDurationMs", root ".maximumDurationMs", \
    PRESENTATION_PATHS(root ".appearance"), LAYER_PATHS(root ".appearance", "global")

    constexpr const char* WritablePaths[] = {
        "display.brightness.mode", "display.brightness.manualPercent", "display.brightness.curve",
        "display.brightness.gammaTenths",
        "display.manualViewTimeoutMs", "display.temperatureUnit", "display.pressureUnit", "display.sequence",
        LAYER_PATHS("display.appearance", "enabled"),
        VIEW_PATHS("display.views.time"), "display.use24HourFormat", "display.views.time.blinkColon",
        VIEW_PATHS("display.views.date"), "display.dateFormat",
        VIEW_PATHS("display.views.indoor"), "display.views.indoor.showIcon",
        "display.views.indoor.foregroundMode", "display.views.indoor.temperatureGradient",
        VIEW_PATHS("display.views.outdoor"), "display.views.outdoor.showIcon",
        "display.views.outdoor.foregroundMode", "display.views.outdoor.temperatureGradient",
        VIEW_PATHS("display.views.humidity"), VIEW_PATHS("display.views.pressure"),
        VIEW_PATHS("display.views.text"), "display.views.text.text",
        VIEW_PATHS("display.views.copyright"),
        "aux.shortPress.action", "aux.shortPress.viewId",
        "aux.longPress.action", "aux.longPress.viewId",
        "aux.doublePress.action", "aux.doublePress.viewId",
        APPEARANCE_PATHS("display.overlays.brightness"), "display.overlays.brightness.durationMs",
        APPEARANCE_PATHS("display.overlays.settings"), "display.overlays.settings.inactivityTimeoutMs",
        "display.overlays.settings.editingForegroundColor",
        "sensors.presence.enabled", "sensors.presence.inactivityTimeoutMs",
        "sensors.presence.inactiveMode", "sensors.presence.dimBrightnessPercent",
        "sensors.ambientLight.enabled", "sensors.temperature.enabled",
        "services.dateTime.timezone", "services.dateTime.ntpServers", "services.dateTime.syncIntervalMs",
        "services.weather.enabled", "services.weather.provider", "services.weather.updateIntervalMs",
        "services.weather.retryIntervalMs", "services.weather.requestTimeoutMs", "services.weather.staleTimeoutMs",
        "device.location.countryCode", "device.location.searchTerm"
    };
#undef VIEW_PATHS
#undef APPEARANCE_PATHS
#undef LAYER_PATHS
#undef PRESENTATION_PATHS

    bool under(const char* path, const char* parent)
    {
        const size_t size = std::strlen(parent);
        return std::strncmp(path, parent, size) == 0 && path[size] == '.';
    }

    void patchDiagnostic(const char* stage, const char* reason, const char* path = "")
    {
        Serial.printf("[CONFIG] PATCH %s: %s (%s)\r\n", stage, reason, path);
    }

    bool mergeWritable(JsonObject target, JsonObjectConst patch, const char* parent)
    {
        for (auto entry : patch)
        {
            auto old = target[entry.key()];
            const auto value = entry.value();
            // A request-supplied key may itself contain sensitive text. Only
            // construct or log a leaf path after the canonical lookup succeeds.
            if (entry.key().size() != std::strlen(entry.key().c_str()) || old.isUnbound())
            {
                patchDiagnostic("merge", "unsupported property under", parent);
                return false;
            }
            char path[ConfigurationLimits::MaxValidationPathLength + 1];
            const int written = std::snprintf(path, sizeof(path), "%s%s%s", parent,
                                              *parent ? "." : "", entry.key().c_str());
            if (written < 0 || static_cast<size_t>(written) >= sizeof(path))
                return false;
            bool leaf = false, branch = false;
            for (const auto* field : WritablePaths)
            {
                leaf |= std::strcmp(field, path) == 0;
                branch |= under(field, path);
            }
            if (!leaf && !branch)
            {
                patchDiagnostic("merge", "protected property", path);
                return false;
            }
            if (value.isNull())
            {
                patchDiagnostic("merge", "required property removal", path);
                return false;
            }
            if (old.is<JsonObject>())
            {
                if (!value.is<JsonObjectConst>())
                {
                    patchDiagnostic("merge", "object expected", path);
                    return false;
                }
                if (!mergeWritable(old.as<JsonObject>(), value.as<JsonObjectConst>(), path))
                    return false;
            }
            else
            {
                if (!leaf || value.is<JsonObjectConst>())
                {
                    patchDiagnostic("merge", "invalid property type", path);
                    return false;
                }
                if (!old.set(value))
                {
                    patchDiagnostic("merge", "allocation failed", path);
                    return false;
                }
                if (std::strcmp(path, "services.dateTime.ntpServers") == 0)
                {
                    auto servers = old.as<JsonArray>();
                    if (servers && servers.size())
                        while (servers.size() < ConfigurationLimits::MaxNtpServers)
                            if (!servers.add(""))
                            {
                                patchDiagnostic("merge", "allocation failed", path);
                                return false;
                            }
                }
            }
        }
        return true;
    }

    void logPatchValidation(const char* stage, const ValidationResult& validation)
    {
        const auto* issue = validation.getError(0);
        if (!issue)
            return;
        const char* rule = "invalid value or range";
        switch (issue->code)
        {
            case ValidationErrorCode::MissingProperty:
            case ValidationErrorCode::RequiredValueMissing: rule = "required property missing"; break;
            case ValidationErrorCode::InvalidType: rule = "invalid property type"; break;
            case ValidationErrorCode::UnknownProperty: rule = "unsupported property"; break;
            case ValidationErrorCode::ConflictingValues: rule = "cross-property conflict"; break;
            case ValidationErrorCode::InvalidArrayCount: rule = "invalid array count"; break;
            case ValidationErrorCode::OutOfMemory: rule = "allocation failed"; break;
            case ValidationErrorCode::ValueOutOfRange:
                if (std::strcmp(issue->path, "services.weather") == 0)
                    rule = "weather interval range or cross-property relationship";
                break;
            default: break;
        }
        patchDiagnostic(stage, rule, issue->path);
    }

}

ConfigurationUpdateResult ConfigurationManager::applyMergePatch(
    JsonDocument& patch, const ConfigurationRevision& expected, uint64_t nowMs,
    const ViewRegistry& registry, uint8_t& appendedViews)
{
    using Result = ConfigurationUpdateResult;
    if (_bootId == ConfigurationBootId{})
        return Result::NotInitialized;
    if (expected.boot != _bootId)
        return Result::RevisionConflict;
    const auto status = checkUpdate(expected.revision);
    if (status != Result::Success)
        return status;

    if (!patch.is<JsonObject>())
        return Result::ValidationFailed;

    const bool replaceSequence = !patch.as<JsonObjectConst>()["display"]["sequence"].isUnbound();
    std::unique_ptr<ApplicationConfig> candidate;
    {
        JsonDocument candidateDocument;
        if (!ConfigurationSerializer::buildDocument(_config, candidateDocument))
        {
            patchDiagnostic("serialize", "canonical document creation failed");
            return Result::ResourceUnavailable;
        }
        if (!mergeWritable(candidateDocument.as<JsonObject>(), patch.as<JsonObjectConst>(), ""))
            return candidateDocument.overflowed() ? Result::ResourceUnavailable : Result::ValidationFailed;
        auto location = candidateDocument["device"]["location"].as<JsonObject>();
        if (location["countryCode"] != _config.device.location.countryCode ||
            location["searchTerm"] != _config.device.location.searchTerm)
        {
            location["name"] = "";
            location["latitude"] = nullptr;
            location["longitude"] = nullptr;
        }
        patch.clear();
        candidate.reset(new (std::nothrow) ApplicationConfig{});
        auto validation = std::unique_ptr<ValidationResult>(new (std::nothrow) ValidationResult{});
        if (!candidate || !validation)
        {
            patchDiagnostic("decode", "allocation failed");
            return Result::ResourceUnavailable;
        }
        if (!ConfigurationSerializer::decodeDocument(candidateDocument.as<JsonVariantConst>(), *candidate, *validation))
        {
            logPatchValidation("decode", *validation);
            return Result::ValidationFailed;
        }
    }
    const auto settings = EditableSettings::from(*candidate);
    const auto* services = &candidate->services;
    return acceptSettings(settings, *services, nowMs, registry, appendedViews, std::move(candidate), replaceSequence);
}

ConfigurationUpdateResult ConfigurationManager::applyEdit(
    const ConfigurationEdit& edit, const ConfigurationRevision& expected, uint64_t nowMs,
    const ViewRegistry& registry, uint8_t& appendedViews)
{
    appendedViews = 0;
    if (_bootId == ConfigurationBootId{})
        return ConfigurationUpdateResult::NotInitialized;
    if (expected.boot != _bootId)
        return ConfigurationUpdateResult::RevisionConflict;
    const auto status = checkUpdate(expected.revision);
    return status == ConfigurationUpdateResult::Success ?
        acceptSettings(edit.settings, edit.services, nowMs, registry, appendedViews) : status;
}

ConfigurationUpdateResult ConfigurationManager::acceptSettings(
    const EditableSettings& values, const ServicesConfig& services, uint64_t nowMs,
    const ViewRegistry& registry, uint8_t& appendedViews, std::unique_ptr<ApplicationConfig> patchCandidate,
    bool replaceSequence)
{
    appendedViews = 0;
    const auto old = editableSettings();
    const bool patch = static_cast<bool>(patchCandidate);
    const auto& currentDisplay = _config.display;
    if (!patch && values == old && sameServices(services, _config.services))
        return ConfigurationUpdateResult::Success;

    auto candidate = std::move(patchCandidate);
    if (!candidate)
        candidate.reset(new (std::nothrow) ApplicationConfig(_config));
    std::unique_ptr<ValidationResult> validation(new (std::nothrow) ValidationResult{});
    if (!candidate || !validation)
    {
        if (patch)
            patchDiagnostic("validate", "allocation failed");
        return patch ? ConfigurationUpdateResult::ResourceUnavailable : ConfigurationUpdateResult::PersistenceFailed;
    }

    if (!patch)
    {
        values.apply(*candidate);
        candidate->services = services;
    }
    uint8_t inserted = 0;
    auto& sequence = candidate->display.sequence;
    const bool sequenceReplaced = patch && !sameSequence(sequence, currentDisplay.sequence);
    for (size_t view = 0; view < NormalViewCount; ++view)
    {
        if (values.viewModes[view] == old.viewModes[view] ||
            values.viewModes[view] != ViewMode::Auto)
            continue;
        if (!replaceSequence && !hasSequenceEntry(sequence, view))
        {
            if (sequence.entryCount >= ConfigurationLimits::MaxDisplaySequenceEntries)
                return ConfigurationUpdateResult::ValidationFailed;
            appendSequenceEntry(sequence, view);
            inserted |= 1U << view;
        }

    }
    if (!ConfigurationValidator::validate(*candidate, registry, *validation))
    {
        if (patch)
            logPatchValidation("validate", *validation);
        return ConfigurationUpdateResult::ValidationFailed;
    }

    const auto& nextDisplay = candidate->display;
    const bool liveChanged = !(values == old) ||
        nextDisplay.brightness.manualPercent != currentDisplay.brightness.manualPercent;
    const bool curveChanged = !nextDisplay.brightness.sameAutomaticPolicy(currentDisplay.brightness);
    const bool locationChanged = patch && !sameLocationInputs(candidate->device.location, _config.device.location);
    const bool displayChanged = !sameSequence(sequence, currentDisplay.sequence) ||
                                !sameViewPresentation(nextDisplay.views, currentDisplay.views) ||
                                !sameOverlays(nextDisplay.overlays, currentDisplay.overlays) ||
                                !(nextDisplay.appearance == currentDisplay.appearance);
    const bool auxChanged = patch && !sameAux(candidate->aux, _config.aux);
    if (patch && !liveChanged && !curveChanged && !displayChanged && !locationChanged &&
        !auxChanged && sameServices(candidate->services, _config.services))
        return ConfigurationUpdateResult::Success;

    portENTER_CRITICAL(&_snapshotLock);
    if (locationChanged || _config.services.weather.enabled != candidate->services.weather.enabled)
        ++_weatherEpoch;
    _locationTimeoutMs = candidate->services.weather.requestTimeoutMs;
    replaceActiveConfigLocked(*candidate);
    ++_revision;
    appendedViews = inserted;
    _pendingSequenceAppends |= inserted;
    if (sequenceReplaced)
    {
        _sequenceReplacementPending = !sameSequence(_config.display.sequence, _savedDisplay.sequence);
        _pendingSequenceAppends = 0;
    }
    if (locationChanged)
        ++_locationGeneration;
    if (liveChanged || displayChanged || curveChanged)
        _runtime = ConfigurationRuntime::PendingHandoff;
    if (_hasPersistedConfig && !_pendingSequenceAppends && values == _savedSettings &&
        sameAux(_config.aux, _savedAux) &&
        sameServices(_config.services, _savedServices) && sameViewPresentation(_config.display.views, _savedDisplay.views) &&
        sameOverlays(_config.display.overlays, _savedDisplay.overlays) &&
        _config.display.appearance == _savedDisplay.appearance &&
        sameSequence(_config.display.sequence, _savedDisplay.sequence) &&
        sameLocation(_config.device.location, _savedLocation) &&
        _config.display.brightness.sameAutomaticPolicy(_savedDisplay.brightness) &&
        _savedDisplay.brightness.manualPercent == _config.display.brightness.manualPercent)
    {
        _settingsSave.clear();
        _saveFailed = false;
    }
    else
        _settingsSave.schedule(nowMs);
    portEXIT_CRITICAL(&_snapshotLock);
    return ConfigurationUpdateResult::Success;
}

ConfigurationUpdateResult ConfigurationManager::persistSettings(
    uint64_t nowMs, const ViewRegistry& registry, const BrightnessChange& brightness,
    const LocationConfig* resolved, uint64_t lookupGeneration, const FlashWriteGuard* protection)
{
    if (resolved && !matchesResolution(*resolved, lookupGeneration))
        return ConfigurationUpdateResult::RevisionConflict;
    if (!_settingsSave.ready(nowMs))
        return ConfigurationUpdateResult::Success;

    const auto status = checkUpdate(_revision);
    if (status != ConfigurationUpdateResult::Success)
    {
        portENTER_CRITICAL(&_snapshotLock);
        _settingsSave.schedule(nowMs);
        portEXIT_CRITICAL(&_snapshotLock);
        return status;
    }

    std::unique_ptr<ApplicationConfig> candidate(new (std::nothrow) ApplicationConfig(_config));
    std::unique_ptr<ValidationResult> validation(new (std::nothrow) ValidationResult{});
    if (!candidate || !validation)
    {
        portENTER_CRITICAL(&_snapshotLock);
        _settingsSave.schedule(nowMs);
        _saveFailed = true;
        portEXIT_CRITICAL(&_snapshotLock);
        return ConfigurationUpdateResult::PersistenceFailed;
    }

    const bool locationChanged = resolved && !sameLocation(*resolved, _config.device.location);
    if (resolved)
        candidate->device.location = *resolved;

    auto& next = candidate->display.brightness;
    const auto& current = _config.display.brightness;
    if (brightness.manualPercent)
        next.manualPercent = brightness.manualPercent;
    if (brightness.automaticCorrectionPercent)
        next.automaticCorrectionPercent = brightness.automaticCorrectionPercent;
    const bool brightnessChanged = next.manualPercent != current.manualPercent ||
                                   next.automaticCorrectionPercent != current.automaticCorrectionPercent;

    if ((resolved && !_configurationStorage) ||
        !ConfigurationValidator::validate(*candidate, registry, *validation) ||
        (_configurationStorage && _configurationStorage->saveConfiguration(
            *candidate, registry, *validation, protection) != ConfigurationStorageResult::Success))
    {
        portENTER_CRITICAL(&_snapshotLock);
        _settingsSave.schedule(nowMs);
        _saveFailed = true;
        portEXIT_CRITICAL(&_snapshotLock);
        return ConfigurationUpdateResult::PersistenceFailed;
    }

    portENTER_CRITICAL(&_snapshotLock);
    replaceActiveConfigLocked(*candidate);
    if (locationChanged)
        ++_locationGeneration;
    if (brightnessChanged || locationChanged)
        ++_revision;
    _savedSettings = editableSettings();
    _savedServices = _config.services;
    _savedAux = _config.aux;
    _savedDisplay = _config.display;
    _savedLocation = _config.device.location;
    _savedLocationKnown = _configurationStorage != nullptr;
    _sequenceReplacementPending = false;
    _hasPersistedConfig = true;
    _saveFailed = false;
    _pendingSequenceAppends = 0;
    _settingsSave.clear();
    portEXIT_CRITICAL(&_snapshotLock);
    return ConfigurationUpdateResult::Success;
}

ConfigurationUpdateResult ConfigurationManager::flushForRestart(
    uint64_t nowMs, const ViewRegistry& registry, const BrightnessChange& brightness,
    const FlashWriteGuard& protection)
{
    if (_resetLocked)
        return ConfigurationUpdateResult::ResetPending;
    if (_settingsSave.pending())
    {
        portENTER_CRITICAL(&_snapshotLock);
        _settingsSave.schedule(nowMs - ConfigurationSaveDelayMs);
        portEXIT_CRITICAL(&_snapshotLock);
        return persistSettings(nowMs, registry, brightness, nullptr, 0, &protection);
    }
    return commitBrightness(brightness, registry, &protection);
}

ConfigurationUpdateResult ConfigurationManager::factoryReset(
    const ViewRegistry& registry, ValidationResult& validation, bool prepareOnly,
    const FlashWriteGuard* protection)
{
    using Result = ConfigurationUpdateResult;
    if (!_credentialStorage)
        return Result::PersistenceFailed;

    const auto marker = _credentialStorage->resetMarker();
    if (marker != ResetMarker::Clear)
    {
        portENTER_CRITICAL(&_snapshotLock);
        _resetLocked = true;
        portEXIT_CRITICAL(&_snapshotLock);
    }

    const auto fail = [&]()
    {
        return _resetLocked ? Result::ResetPending : Result::PersistenceFailed;
    };
    if (marker == ResetMarker::Unavailable || !_configurationStorage ||
        !_configurationStorage->isAvailable())
    {
        Serial.println("[RESET] Storage unavailable");
        return fail();
    }

    std::unique_ptr<ApplicationConfig> defaults(new (std::nothrow) ApplicationConfig{});
    if (!defaults)
        return fail();
    ConfigurationDefaults::apply(*defaults, _profile);
    if (!ConfigurationValidator::validate(*defaults, registry, validation))
        return fail();

    if (marker == ResetMarker::Clear && !_credentialStorage->setResetMarker(true, protection))
    {
        const bool pending = _credentialStorage->resetMarker() != ResetMarker::Clear;
        portENTER_CRITICAL(&_snapshotLock);
        _resetLocked = pending;
        portEXIT_CRITICAL(&_snapshotLock);
        Serial.println("[RESET] Could not persist reset marker");
        return fail();
    }

    portENTER_CRITICAL(&_snapshotLock);
    _resetLocked = true;
    portEXIT_CRITICAL(&_snapshotLock);
    if (prepareOnly)
        return Result::Success;

    portENTER_CRITICAL(&_snapshotLock);
    ++_locationGeneration;
    _pendingSequenceAppends = 0;
    _settingsSave.clear();
    portEXIT_CRITICAL(&_snapshotLock);
    const auto stored = _configurationStorage->restoreFactoryConfiguration(
        *defaults, registry, validation, protection);
    if (stored != ConfigurationStorageResult::Success)
    {
        Serial.printf("[RESET] Default configuration write failed (%u)\r\n", static_cast<unsigned>(stored));
        return Result::ResetPending;
    }

    if (_credentialStorage->clearWiFiCredentials(protection) != CredentialStorageResult::Success ||
        _credentialStorage->clearAdministratorCredentials(protection) != CredentialStorageResult::Success)
    {
        Serial.println("[RESET] Credential removal failed");
        return Result::ResetPending;
    }
    WiFiCredentials cleared{};
    if (_credentialStorage->loadWiFiCredentials(cleared) != CredentialStorageResult::CredentialsNotFound ||
        !_credentialStorage->setResetMarker(false, protection))
    {
        Serial.println("[RESET] Could not verify credential removal or clear reset marker");
        return Result::ResetPending;
    }

    portENTER_CRITICAL(&_snapshotLock);
    replaceActiveConfigLocked(*defaults);
    _savedSettings = editableSettings();
    _savedServices = _config.services;
    _savedAux = _config.aux;
    _savedDisplay = _config.display;
    _savedLocation = _config.device.location;
    _savedLocationKnown = true;
    _sequenceReplacementPending = false;
    _hasPersistedConfig = true;
    _saveFailed = false;
    _wifiCredentials = {};
    _resetLocked = false;
    if (_revision < std::numeric_limits<uint32_t>::max())
        ++_revision;
    portEXIT_CRITICAL(&_snapshotLock);

    Serial.println("[RESET] Factory defaults restored");
    return Result::Success;
}

bool ConfigurationManager::hasWiFiCredentials() const
{
    return _initialized && _wifiCredentials.ssid[0] != '\0';
}

ConfigurationUpdateResult ConfigurationManager::checkUpdate(
    uint32_t expectedRevision) const
{
    if (_resetLocked)
        return ConfigurationUpdateResult::ResetPending;
    if (!_initialized)
        return ConfigurationUpdateResult::NotInitialized;

    if (expectedRevision != _revision)
        return ConfigurationUpdateResult::RevisionConflict;

    if (_revision == std::numeric_limits<uint32_t>::max())
        return ConfigurationUpdateResult::RevisionExhausted;

    return ConfigurationUpdateResult::Success;
}

ConfigurationUpdateResult ConfigurationManager::replaceWiFiCredentials(
    const WiFiCredentials& candidate,
    uint32_t expectedRevision, const FlashWriteGuard* protection)
{
    const auto status = checkUpdate(expectedRevision);
    if (status != ConfigurationUpdateResult::Success)
        return status;

    const size_t ssidLength =
        strnlen(candidate.ssid, sizeof(candidate.ssid));
    const size_t passwordLength =
        strnlen(candidate.password, sizeof(candidate.password));

    if (ssidLength == 0 ||
        ssidLength == sizeof(candidate.ssid) ||
        passwordLength == sizeof(candidate.password))
    {
        return ConfigurationUpdateResult::InvalidCredentials;
    }

    WiFiCredentials normalized{};
    std::strcpy(normalized.ssid, candidate.ssid);
    std::strcpy(normalized.password, candidate.password);

    if (_credentialStorage != nullptr)
    {
        const auto result =
            _credentialStorage->saveWiFiCredentials(normalized, protection);

        if (result != CredentialStorageResult::Success)
        {
            Serial.printf("[CONFIG] Credential persistence failed, result: %u\r\n",
                          static_cast<unsigned>(result));
            return ConfigurationUpdateResult::PersistenceFailed;
        }
    }

    _wifiCredentials = normalized;
    _wifiCredentialsMissing = false;
    portENTER_CRITICAL(&_snapshotLock);
    ++_revision;
    portEXIT_CRITICAL(&_snapshotLock);
    return ConfigurationUpdateResult::Success;
}

ConfigurationUpdateResult ConfigurationManager::clearWiFiCredentials(
    uint32_t expectedRevision)
{
    const auto status = checkUpdate(expectedRevision);
    if (status != ConfigurationUpdateResult::Success)
        return status;

    if (_credentialStorage != nullptr)
    {
        const auto result = _credentialStorage->clearWiFiCredentials();

        if (result != CredentialStorageResult::Success)
        {
            Serial.printf("[CONFIG] Credential removal failed, result: %u\r\n",
                          static_cast<unsigned>(result));
            return ConfigurationUpdateResult::PersistenceFailed;
        }
    }

    _wifiCredentials = WiFiCredentials{};
    _wifiCredentialsMissing = true;
    portENTER_CRITICAL(&_snapshotLock);
    ++_revision;
    portEXIT_CRITICAL(&_snapshotLock);
    return ConfigurationUpdateResult::Success;
}
