#include <Arduino.h>
#include <cstring>
#include <limits>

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

    if (_configurationStorage != nullptr)
    {
        const auto storageResult =
            _configurationStorage->loadConfiguration(
                _config,
                viewRegistry,
                result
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
    }

    loadCredentials();

    result.clear();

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
    const ApplicationConfig& candidate,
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

    if (_configurationStorage != nullptr)
    {
        const auto storageResult =
            _configurationStorage->saveConfiguration(
                candidate,
                viewRegistry,
                result
            );

        if (storageResult !=
            ConfigurationStorageResult::Success)
        {
            Serial.printf(
                "[CONFIG] Configuration persistence failed, "
                "result: %u\r\n",
                static_cast<unsigned>(storageResult)
            );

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

    if (ssidChanged)
    {
        loadCredentials();
    }

    ++_revision;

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
