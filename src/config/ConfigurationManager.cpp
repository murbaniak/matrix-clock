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
    bool sameServices(const ServicesConfig& a, const ServicesConfig& b)
    {
        const auto& x = a.wifi;
        const auto& y = b.wifi;
        if (x.enabled != y.enabled || std::strncmp(x.ssid, y.ssid, sizeof(x.ssid)) || x.channel != y.channel ||
            x.connectionTimeoutMs != y.connectionTimeoutMs || x.reconnectDelayMs != y.reconnectDelayMs ||
            x.pollIntervalMs != y.pollIntervalMs || std::strncmp(a.dateTime.timezone, b.dateTime.timezone, sizeof(a.dateTime.timezone)) ||
            a.dateTime.syncIntervalMs != b.dateTime.syncIntervalMs)
            return false;
        for (size_t i = 0; i < ConfigurationLimits::MaxNtpServers; ++i)
            if (std::strncmp(a.dateTime.ntpServers[i], b.dateTime.ntpServers[i], sizeof(a.dateTime.ntpServers[i])))
                return false;
        const auto& u = a.weather;
        const auto& v = b.weather;
        return u.enabled == v.enabled && u.provider == v.provider && u.updateIntervalMs == v.updateIntervalMs &&
               u.retryIntervalMs == v.retryIntervalMs && u.requestTimeoutMs == v.requestTimeoutMs &&
               u.staleTimeoutMs == v.staleTimeoutMs;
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
        const auto storageResult =
            _configurationStorage->loadConfiguration(
                _config,
                viewRegistry,
                result, &migrated, &sourceVersion
            );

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

    loadCredentials();

    result.clear();

    _savedSettings = EditableSettings::from(_config);
    _savedServices = _startupServices = _config.services;
    _locationTimeoutMs = _config.services.weather.requestTimeoutMs;
    _saveFailed = !_hasPersistedConfig;
    _revision = 1;
    _initialized = true;

    return true;
}

void ConfigurationManager::loadCredentials()
{
    _wifiCredentials = WiFiCredentials{};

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
        if (std::strcmp(
                storedCredentials.ssid,
                _config.services.wifi.ssid
            ) != 0)
        {
            Serial.println(
                "[CONFIG] Stored credentials do not "
                "match configured Wi-Fi SSID"
            );

            return;
        }

        _wifiCredentials = storedCredentials;

        Serial.println(
            "[CONFIG] Matching Wi-Fi credentials loaded"
        );

        return;
    }

    if (credentialResult ==
        CredentialStorageResult::CredentialsNotFound)
    {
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

bool ConfigurationManager::getOwnedSnapshot(ConfigurationSnapshot& snapshot) const
{
    if (_bootId == ConfigurationBootId{} || _resetLocked || !_initialized)
        return false;
    snapshot.config = _config;
    snapshot.revision = {_bootId, _revision};
    snapshot.persistence = _saveFailed ? ConfigurationPersistence::Failed :
        _settingsSave.pending() ? ConfigurationPersistence::Pending : ConfigurationPersistence::Saved;
    snapshot.runtime = _runtime;
    snapshot.restartRequired = !sameServices(_config.services, _startupServices);
    return true;
}

bool ConfigurationManager::getWiFiCredentials(
    WiFiCredentials& credentials
) const
{
    if (!_initialized)
    {
        return false;
    }

    credentials = _wifiCredentials;

    return true;
}

ConfigurationUpdateResult
ConfigurationManager::replaceConfiguration(
    const ApplicationConfig& requested,
    uint32_t expectedRevision,
    const ViewRegistry& viewRegistry,
    ValidationResult& result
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
    if (std::strncmp(location.countryCode, current.countryCode, sizeof(location.countryCode)) != 0 ||
        std::strncmp(location.postalCode, current.postalCode, sizeof(location.postalCode)) != 0)
    {
        adjusted.reset(new (std::nothrow) ApplicationConfig(requested));
        if (!adjusted)
            return ConfigurationUpdateResult::PersistenceFailed;
        auto& next = adjusted->device.location;
        next.name[0] = '\0';
        next.latitude = next.longitude = 0;
        next.resolved = false;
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
                if (_pendingSequenceAppends & (1U << i))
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
        if (deferServices || deferAppends || !(persisted == EditableSettings::from(candidate)))
        {
            saveCandidate.reset(new (std::nothrow) ApplicationConfig(candidate));
            if (!saveCandidate)
                return ConfigurationUpdateResult::PersistenceFailed;
            persisted.apply(*saveCandidate);
            if (deferServices)
                saveCandidate->services = _savedServices;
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
            saveCandidate ? *saveCandidate : candidate, viewRegistry, result);
        if (storageResult != ConfigurationStorageResult::Success)
        {
            Serial.printf("[CONFIG] Configuration persistence failed, result: %u\r\n",
                          static_cast<unsigned>(storageResult));
            return ConfigurationUpdateResult::PersistenceFailed;
        }
    }

    const bool ssidChanged =
        std::strcmp(
            _config.services.wifi.ssid,
            candidate.services.wifi.ssid
        ) != 0;

    // Commit only after successful persistence.

    const auto& nextLocation = candidate.device.location;
    const bool locationTimeoutChanged =
        candidate.services.weather.requestTimeoutMs != _config.services.weather.requestTimeoutMs;
    if (locationTimeoutChanged)
        _locationTimeoutMs = candidate.services.weather.requestTimeoutMs;
    if (std::strcmp(nextLocation.countryCode, current.countryCode) ||
        std::strcmp(nextLocation.postalCode, current.postalCode) ||
        nextLocation.resolved != current.resolved ||
        nextLocation.latitude != current.latitude || nextLocation.longitude != current.longitude ||
        locationTimeoutChanged)
        ++_locationGeneration;
    _config = candidate;
    _savedSettings = persisted;
    _savedServices = saveCandidate ? saveCandidate->services : candidate.services;
    _hasPersistedConfig = true;
    _pendingSequenceAppends = pendingAppends;
    if (!_pendingSequenceAppends && _savedSettings == editableSettings() && !deferServices)
    {
        _settingsSave.clear();
        _saveFailed = false;
    }

    if (ssidChanged)
    {
        loadCredentials();
    }

    ++_revision;

    return ConfigurationUpdateResult::Success;
}
LocationResolutionRequest ConfigurationManager::locationResolutionRequest() const
{
    return {_config.device.location, _locationTimeoutMs, _locationGeneration};
}

ConfigurationUpdateResult ConfigurationManager::commitResolvedLocation(
    const LocationConfig& location, uint64_t generation, const ViewRegistry& registry)
{
    const auto status = checkUpdate(_revision);
    if (status != ConfigurationUpdateResult::Success)
        return status;
    if (generation != _locationGeneration)
        return ConfigurationUpdateResult::RevisionConflict;

    const auto& current = _config.device.location;
    if (current.resolved || !location.resolved ||
        std::strncmp(current.countryCode, location.countryCode, sizeof(current.countryCode)) ||
        std::strncmp(current.postalCode, location.postalCode, sizeof(current.postalCode)))
        return ConfigurationUpdateResult::RevisionConflict;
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
    const BrightnessChange& change, const ViewRegistry& registry)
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
    return replaceConfiguration(*candidate, _revision, registry, *validation);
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
    const ViewRegistry& registry, uint8_t& appendedViews)
{
    const auto old = editableSettings();
    const bool liveChanged = !(values == old);
    if (!liveChanged && sameServices(services, _config.services))
        return ConfigurationUpdateResult::Success;

    std::unique_ptr<ApplicationConfig> candidate(new (std::nothrow) ApplicationConfig(_config));
    std::unique_ptr<ValidationResult> validation(new (std::nothrow) ValidationResult{});
    if (!candidate || !validation)
        return ConfigurationUpdateResult::PersistenceFailed;

    values.apply(*candidate);
    candidate->services = services;
    uint8_t inserted = 0;
    auto& sequence = candidate->display.sequence;
    for (size_t view = 0; view < NormalViewCount; ++view)
    {
        if (values.viewModes[view] == old.viewModes[view] || values.viewModes[view] != ViewMode::Auto)
            continue;
        bool present = false;
        for (size_t i = 0; i < sequence.entryCount; ++i)
            present |= std::strcmp(sequence.entries[i].id, NormalViewIds[view]) == 0;
        if (present)
            continue;
        if (sequence.entryCount >= ConfigurationLimits::MaxDisplaySequenceEntries)
            return ConfigurationUpdateResult::ValidationFailed;
        auto& entry = sequence.entries[sequence.entryCount++];
        std::strcpy(entry.id, NormalViewIds[view]);
        entry.durationMs = DisplaySequenceConfig::DefaultDurationsMs[view];
        inserted |= 1U << view;
    }
    if (!ConfigurationValidator::validate(*candidate, registry, *validation))
        return ConfigurationUpdateResult::ValidationFailed;

    _config = *candidate;
    ++_revision;
    appendedViews = inserted;
    _pendingSequenceAppends |= inserted;
    if (liveChanged)
        _runtime = ConfigurationRuntime::PendingHandoff;
    if (_hasPersistedConfig && !_pendingSequenceAppends && values == _savedSettings &&
        sameServices(_config.services, _savedServices))
    {
        _settingsSave.clear();
        _saveFailed = false;
    }
    else
        _settingsSave.schedule(nowMs);
    return ConfigurationUpdateResult::Success;
}

ConfigurationUpdateResult ConfigurationManager::persistSettings(
    uint64_t nowMs, const ViewRegistry& registry, const BrightnessChange& brightness)
{
    if (!_settingsSave.ready(nowMs))
        return ConfigurationUpdateResult::Success;

    const auto status = checkUpdate(_revision);
    if (status != ConfigurationUpdateResult::Success)
    {
        _settingsSave.schedule(nowMs);
        return status;
    }

    std::unique_ptr<ApplicationConfig> candidate(new (std::nothrow) ApplicationConfig(_config));
    std::unique_ptr<ValidationResult> validation(new (std::nothrow) ValidationResult{});
    if (!candidate || !validation)
    {
        _settingsSave.schedule(nowMs);
        _saveFailed = true;
        return ConfigurationUpdateResult::PersistenceFailed;
    }

    auto& next = candidate->display.brightness;
    const auto& current = _config.display.brightness;
    if (brightness.manualPercent)
        next.manualPercent = brightness.manualPercent;
    if (brightness.automaticCorrectionPercent)
        next.automaticCorrectionPercent = brightness.automaticCorrectionPercent;
    const bool brightnessChanged = next.manualPercent != current.manualPercent ||
                                   next.automaticCorrectionPercent != current.automaticCorrectionPercent;

    if (!ConfigurationValidator::validate(*candidate, registry, *validation) ||
        (_configurationStorage && _configurationStorage->saveConfiguration(
            *candidate, registry, *validation) != ConfigurationStorageResult::Success))
    {
        _settingsSave.schedule(nowMs);
        _saveFailed = true;
        return ConfigurationUpdateResult::PersistenceFailed;
    }

    _config = *candidate;
    if (brightnessChanged)
        ++_revision;
    _savedSettings = editableSettings();
    _savedServices = _config.services;
    _hasPersistedConfig = true;
    _saveFailed = false;
    _pendingSequenceAppends = 0;
    _settingsSave.clear();
    return ConfigurationUpdateResult::Success;
}

ConfigurationUpdateResult ConfigurationManager::flushForRestart(
    uint64_t nowMs, const ViewRegistry& registry, const BrightnessChange& brightness)
{
    if (_resetLocked)
        return ConfigurationUpdateResult::ResetPending;
    if (_settingsSave.pending())
    {
        _settingsSave.schedule(nowMs - ConfigurationSaveDelayMs);
        return persistSettings(nowMs, registry, brightness);
    }
    return commitBrightness(brightness, registry);
}

ConfigurationUpdateResult ConfigurationManager::factoryReset(
    const ViewRegistry& registry, ValidationResult& validation)
{
    using Result = ConfigurationUpdateResult;
    if (!_credentialStorage)
        return Result::PersistenceFailed;

    const auto marker = _credentialStorage->resetMarker();
    if (marker != ResetMarker::Clear)
        _resetLocked = true;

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

    if (marker == ResetMarker::Clear && !_credentialStorage->setResetMarker(true))
    {
        _resetLocked = _credentialStorage->resetMarker() != ResetMarker::Clear;
        Serial.println("[RESET] Could not persist reset marker");
        return fail();
    }

    _resetLocked = true;
    ++_locationGeneration;
    _pendingSequenceAppends = 0;
    _settingsSave.clear();
    const auto stored = _configurationStorage->restoreFactoryConfiguration(*defaults, registry, validation);
    if (stored != ConfigurationStorageResult::Success)
    {
        Serial.printf("[RESET] Default configuration write failed (%u)\r\n", static_cast<unsigned>(stored));
        return Result::ResetPending;
    }

    if (_credentialStorage->clearWiFiCredentials() != CredentialStorageResult::Success ||
        _credentialStorage->clearAdministratorCredentials() != CredentialStorageResult::Success)
    {
        Serial.println("[RESET] Credential removal failed");
        return Result::ResetPending;
    }
    WiFiCredentials cleared{};
    if (_credentialStorage->loadWiFiCredentials(cleared) != CredentialStorageResult::CredentialsNotFound ||
        !_credentialStorage->setResetMarker(false))
    {
        Serial.println("[RESET] Could not verify credential removal or clear reset marker");
        return Result::ResetPending;
    }

    _config = *defaults;
    _savedSettings = editableSettings();
    _savedServices = _config.services;
    _hasPersistedConfig = true;
    _saveFailed = false;
    _wifiCredentials = {};
    _resetLocked = false;
    if (_revision < std::numeric_limits<uint32_t>::max())
        ++_revision;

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
    uint32_t expectedRevision)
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
        passwordLength == sizeof(candidate.password) ||
        std::strcmp(candidate.ssid, _config.services.wifi.ssid) != 0)
    {
        return ConfigurationUpdateResult::InvalidCredentials;
    }

    WiFiCredentials normalized{};
    std::strcpy(normalized.ssid, candidate.ssid);
    std::strcpy(normalized.password, candidate.password);

    if (_credentialStorage != nullptr)
    {
        const auto result =
            _credentialStorage->saveWiFiCredentials(normalized);

        if (result != CredentialStorageResult::Success)
        {
            Serial.printf("[CONFIG] Credential persistence failed, result: %u\r\n",
                          static_cast<unsigned>(result));
            return ConfigurationUpdateResult::PersistenceFailed;
        }
    }

    _wifiCredentials = normalized;
    ++_revision;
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
    ++_revision;
    return ConfigurationUpdateResult::Success;
}
