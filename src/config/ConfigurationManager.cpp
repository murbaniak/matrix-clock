#include <Arduino.h>
#include <cstring>
#include <limits>
#include <memory>
#include <new>

#include "ConfigurationManager.h"
#include "ConfigurationValidator.h"
#include "ConfigurationStorage.h"
#include "CredentialStorage.h"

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

    bool configurationLoaded = false;
    bool firstBoot = false;
    bool migrated = false;

    if (_configurationStorage != nullptr)
    {
        const auto storageResult =
            _configurationStorage->loadConfiguration(
                _config,
                viewRegistry,
                result, &migrated
            );

        configurationLoaded =
            storageResult ==
            ConfigurationStorageResult::Success;

        firstBoot =
            storageResult ==
            ConfigurationStorageResult::FileNotFound;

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

            if (storageResult ==
                ConfigurationStorageResult::Success)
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
            const auto saved = _configurationStorage->saveConfiguration(
                _config, viewRegistry, result);
            if (saved == ConfigurationStorageResult::Success)
            {
                Serial.println("[CONFIG] Schema 1 migrated and persisted");
            }
            else
            {
                Serial.printf("[CONFIG] Schema 1 migrated in memory, save failed (%u)\r\n",
                              static_cast<unsigned>(saved));
            }
        }
    }

    loadCredentials();

    result.clear();

    _savedSettings = EditableSettings::from(_config);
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
    if (_settingsSave.pending())
    {
        const auto active = editableSettings();
        if (persisted.brightnessMode == active.brightnessMode)
            persisted.brightnessMode = _savedSettings.brightnessMode;
        if (persisted.manualViewTimeoutMs == active.manualViewTimeoutMs)
            persisted.manualViewTimeoutMs = _savedSettings.manualViewTimeoutMs;
        if (persisted.blinkColon == active.blinkColon)
            persisted.blinkColon = _savedSettings.blinkColon;
        if (!(persisted == EditableSettings::from(candidate)))
        {
            saveCandidate.reset(new (std::nothrow) ApplicationConfig(candidate));
            if (!saveCandidate)
                return ConfigurationUpdateResult::PersistenceFailed;
            persisted.apply(*saveCandidate);
        }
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

    _config = candidate;
    _savedSettings = persisted;
    if (_savedSettings == editableSettings())
        _settingsSave.clear();

    if (ssidChanged)
    {
        loadCredentials();
    }

    ++_revision;

    return ConfigurationUpdateResult::Success;
}
ConfigurationUpdateResult ConfigurationManager::commitResolvedLocation(
    const LocationConfig& location, uint32_t expectedRevision, const ViewRegistry& registry)
{
    const auto status = checkUpdate(expectedRevision);
    if (status != ConfigurationUpdateResult::Success)
        return status;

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
    return replaceConfiguration(*candidate, expectedRevision, registry, *validation);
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
    const SettingChange& change, uint64_t nowMs, const ViewRegistry& registry)
{
    const auto status = checkUpdate(_revision);
    if (status != ConfigurationUpdateResult::Success)
        return status;

    auto values = editableSettings();
    if (values.get(change.property) != change.original)
        return ConfigurationUpdateResult::RevisionConflict;
    if (!values.set(change.property, change.proposed))
        return ConfigurationUpdateResult::ValidationFailed;
    if (values == editableSettings())
        return ConfigurationUpdateResult::Success;

    std::unique_ptr<ApplicationConfig> candidate(new (std::nothrow) ApplicationConfig(_config));
    std::unique_ptr<ValidationResult> validation(new (std::nothrow) ValidationResult{});
    if (!candidate || !validation)
        return ConfigurationUpdateResult::PersistenceFailed;

    values.apply(*candidate);
    if (!ConfigurationValidator::validate(*candidate, registry, *validation))
        return ConfigurationUpdateResult::ValidationFailed;

    _config = *candidate;
    ++_revision;
    if (values == _savedSettings)
        _settingsSave.clear();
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
        return ConfigurationUpdateResult::PersistenceFailed;
    }

    _config = *candidate;
    if (brightnessChanged)
        ++_revision;
    _savedSettings = editableSettings();
    _settingsSave.clear();
    return ConfigurationUpdateResult::Success;
}

bool ConfigurationManager::hasWiFiCredentials() const
{
    return _initialized && _wifiCredentials.ssid[0] != '\0';
}

ConfigurationUpdateResult ConfigurationManager::checkUpdate(
    uint32_t expectedRevision) const
{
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
