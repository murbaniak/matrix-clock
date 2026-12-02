#include <Arduino.h>
#include <Preferences.h>
#include <string.h>

#include "CredentialStorage.h"
#include "WiFiCredentials.h"

namespace
{
    bool isValidCredentials(
        const WiFiCredentials& credentials)
    {
        const size_t ssidLength =
            strnlen(
                credentials.ssid,
                sizeof(credentials.ssid)
            );

        const size_t passwordLength =
            strnlen(
                credentials.password,
                sizeof(credentials.password)
            );

        return
            ssidLength > 0 &&
            ssidLength < sizeof(credentials.ssid) &&
            passwordLength < sizeof(credentials.password);
    }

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

        if (type != PT_BLOB)
        {
            return CredentialStorageResult::InvalidCredentials;
        }

        const size_t storedLength =
            preferences.getBytesLength(key);

        if (storedLength == 0)
        {
            return CredentialStorageResult::ReadFailed;
        }

        if (storedLength != sizeof(WiFiCredentials))
        {
            return CredentialStorageResult::InvalidCredentials;
        }

        WiFiCredentials candidate{};

        const size_t bytesRead =
            preferences.getBytes(
                key,
                &candidate,
                sizeof(candidate)
            );

        if (bytesRead != sizeof(candidate))
        {
            return CredentialStorageResult::ReadFailed;
        }

        if (!isValidCredentials(candidate))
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
            WiFiCredentialsKey,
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

    if (!isValidCredentials(credentials))
    {
        return CredentialStorageResult::InvalidCredentials;
    }

    // Normalize the record so that unused bytes
    // do not contain residual credential data.

    WiFiCredentials candidate{};

    strcpy(candidate.ssid, credentials.ssid);
    strcpy(candidate.password, credentials.password);

    Preferences preferences;

    if (!preferences.begin(_namespace, false))
    {
        return CredentialStorageResult::WriteFailed;
    }

    const size_t bytesWritten =
        preferences.putBytes(
            WiFiCredentialsKey,
            &candidate,
            sizeof(candidate)
        );

    preferences.end();

    if (bytesWritten != sizeof(candidate))
    {
        return CredentialStorageResult::WriteFailed;
    }

    WiFiCredentials verified{};

    if (loadWiFiCredentials(verified) !=
        CredentialStorageResult::Success)
    {
        return CredentialStorageResult::WriteFailed;
    }

    if (strcmp(candidate.ssid, verified.ssid) != 0 ||
        strcmp(candidate.password, verified.password) != 0)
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

    if (!preferences.isKey(WiFiCredentialsKey))
    {
        preferences.end();

        return CredentialStorageResult::Success;
    }

    const bool removed =
        preferences.remove(WiFiCredentialsKey);

    preferences.end();

    return removed
        ? CredentialStorageResult::Success
        : CredentialStorageResult::RemoveFailed;
}