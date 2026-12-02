#include <Arduino.h>
#include <Preferences.h>

#include <string.h>

#include "CredentialStorage.h"
#include "WiFiCredentials.h"

namespace
{
    CredentialStorageResult readStoredCredentials(
        Preferences& preferences,
        const char* key,
        WiFiCredentials& credentials)
    {
        const PreferenceType type =
            preferences.getType(key);

        if (type == PT_INVALID)
        {
            return CredentialStorageResult::CredentialsNotFound;
        }

        if (type != PT_STR)
        {
            return CredentialStorageResult::InvalidCredentials;
        }

        WiFiCredentials candidate{};

        const size_t storedLength =
            preferences.getStringLength(key);

        if (storedLength == 0)
        {
            return CredentialStorageResult::ReadFailed;
        }

        if (storedLength > sizeof(candidate.password))
        {
            return CredentialStorageResult::InvalidCredentials;
        }

        const size_t bytesRead =
            preferences.getString(
                key,
                candidate.password,
                sizeof(candidate.password)
            );

        if (bytesRead != storedLength)
        {
            return CredentialStorageResult::ReadFailed;
        }

        if (candidate.password[storedLength - 1] != '\0')
        {
            return CredentialStorageResult::InvalidCredentials;
        }

        const size_t actualLength =
            strnlen(
                candidate.password,
                sizeof(candidate.password)
            );

        if (actualLength + 1 != storedLength)
        {
            return CredentialStorageResult::InvalidCredentials;
        }

        credentials = candidate;

        return CredentialStorageResult::Success;
    }
}

bool CredentialStorage::begin()
{
    if (_available)
    {
        return true;
    }

    Serial.println(
        "[CREDENTIALS] Initializing NVS storage..."
    );

    Preferences preferences;

    if (!preferences.begin(_namespace, false))
    {
        Serial.println(
            "[CREDENTIALS] NVS initialization failed"
        );

        return false;
    }

    preferences.end();

    _available = true;

    Serial.println(
        "[CREDENTIALS] NVS initialized successfully"
    );

    return true;
}

bool CredentialStorage::isAvailable() const
{
    return _available;
}

CredentialStorageResult
CredentialStorage::loadWiFiCredentials(
    WiFiCredentials& credentials)
{
    if (!_available)
    {
        return CredentialStorageResult::StorageUnavailable;
    }

    Preferences preferences;

    if (!preferences.begin(_namespace, true))
    {
        return CredentialStorageResult::ReadFailed;
    }

    const CredentialStorageResult result =
        readStoredCredentials(
            preferences,
            WiFiPasswordKey,
            credentials
        );

    preferences.end();

    return result;
}

CredentialStorageResult
CredentialStorage::saveWiFiCredentials(
    const WiFiCredentials& credentials)
{
    if (!_available)
    {
        return CredentialStorageResult::StorageUnavailable;
    }

    const size_t passwordLength =
        strnlen(
            credentials.password,
            sizeof(credentials.password)
        );

    if (passwordLength == sizeof(credentials.password))
    {
        return CredentialStorageResult::InvalidCredentials;
    }

    Preferences preferences;

    if (!preferences.begin(_namespace, false))
    {
        return CredentialStorageResult::WriteFailed;
    }

    const size_t bytesWritten =
        preferences.putString(
            WiFiPasswordKey,
            credentials.password
        );

    preferences.end();

    if (bytesWritten != passwordLength)
    {
        return CredentialStorageResult::WriteFailed;
    }

    WiFiCredentials verifiedCredentials{};

    const CredentialStorageResult verificationResult =
        loadWiFiCredentials(verifiedCredentials);

    if (verificationResult != CredentialStorageResult::Success)
    {
        return CredentialStorageResult::WriteFailed;
    }

    if (strcmp(
            credentials.password,
            verifiedCredentials.password
        ) != 0)
    {
        return CredentialStorageResult::WriteFailed;
    }

    return CredentialStorageResult::Success;
}

CredentialStorageResult
CredentialStorage::clearWiFiCredentials()
{
    if (!_available)
    {
        return CredentialStorageResult::StorageUnavailable;
    }

    Preferences preferences;

    if (!preferences.begin(_namespace, false))
    {
        return CredentialStorageResult::RemoveFailed;
    }

    if (!preferences.isKey(WiFiPasswordKey))
    {
        preferences.end();

        return CredentialStorageResult::Success;
    }

    const bool removed =
        preferences.remove(WiFiPasswordKey);

    preferences.end();

    if (!removed)
    {
        return CredentialStorageResult::RemoveFailed;
    }

    return CredentialStorageResult::Success;
}