#include <Arduino.h>
#include <Preferences.h>
#include <nvs.h>
#include <esp_random.h>
#include <mbedtls/sha256.h>
#include <mbedtls/platform_util.h>
#include <string.h>
#include <mutex>

#include "CredentialStorage.h"
#include "WiFiCredentials.h"
#include "../core/FlashWriteCoordinator.h"
#include "../services/RestDevelopment.h"
#if MATRIX_CLOCK_HTTP
#include <esp_timer.h>
#endif

// The installed mbed TLS header declares this C symbol without a C++ guard.
extern "C" {
#include <mbedtls/constant_time.h>
}

namespace
{
    constexpr const char* AdministratorKeys[] = {"adminPrimary", "adminAlternate"};
    constexpr char AdministratorSlotKey[] = "adminSlot";
    constexpr uint8_t DefaultAdministratorSlot = 2;
    std::mutex administratorMutex;

    bool readAdministratorSlot(nvs_handle_t handle, uint8_t& slot)
    {
        slot = 0;
        const auto result = nvs_get_u8(handle, AdministratorSlotKey, &slot);
        if (result == ESP_ERR_NVS_NOT_FOUND)
        {
            nvs_type_t type;
            slot = DefaultAdministratorSlot;
            return nvs_find_key(handle, AdministratorSlotKey, &type) == ESP_ERR_NVS_NOT_FOUND &&
                nvs_find_key(handle, AdministratorKeys[0], &type) == ESP_ERR_NVS_NOT_FOUND &&
                nvs_find_key(handle, AdministratorKeys[1], &type) == ESP_ERR_NVS_NOT_FOUND;
        }
        return result == ESP_OK && slot <= DefaultAdministratorSlot;
    }

    constexpr uint8_t AdministratorVersion = 2;
    struct AdministratorRecord
    {
        uint8_t version;
        uint8_t salt[16];
        uint8_t verifier[32];
    };
    static_assert(sizeof(AdministratorRecord) == 49);

    bool deriveAdministratorVerifier(const uint8_t* password, size_t length,
                                     const AdministratorRecord& record, uint8_t* verifier)
    {
        mbedtls_sha256_context context;
        mbedtls_sha256_init(&context);
        const bool derived = mbedtls_sha256_starts(&context, 0) == 0 &&
            mbedtls_sha256_update(&context, record.salt, sizeof(record.salt)) == 0 &&
            mbedtls_sha256_update(&context, password, length) == 0 &&
            mbedtls_sha256_finish(&context, verifier) == 0;
        mbedtls_sha256_free(&context);
        return derived;
    }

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

CredentialStorage::CredentialStorage(FlashWriteCoordinator& flashWriteCoordinator)
    : _flashWriteCoordinator(flashWriteCoordinator)
{
}

void CredentialStorage::enableRuntimeWriteProtection()
{
    _runtimeWriteProtection = true;
}

bool CredentialStorage::protectWrite(FlashWriteGuard& acquired, const FlashWriteGuard* protection)
{
    if (protection)
        return _flashWriteCoordinator.protects(*protection);

    if (!_runtimeWriteProtection)
        return true;

    acquired = _flashWriteCoordinator.acquire();
    return static_cast<bool>(acquired);
}

bool CredentialStorage::begin()
{
    if (_available)
    {
        return true;
    }

    FlashWriteGuard guard;
    if (!protectWrite(guard, nullptr))
        return false;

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
    const WiFiCredentials& credentials, const FlashWriteGuard* protection)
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

    FlashWriteGuard guard;
    if (!protectWrite(guard, protection))
        return CredentialStorageResult::WriteFailed;

    WiFiCredentials previous{};
    const auto prior = loadWiFiCredentials(previous);
    if (prior != CredentialStorageResult::Success && prior != CredentialStorageResult::CredentialsNotFound)
        return CredentialStorageResult::ReadFailed;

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

    WiFiCredentials verified{};
    if (bytesWritten == sizeof(candidate) &&
        loadWiFiCredentials(verified) == CredentialStorageResult::Success &&
        strcmp(candidate.ssid, verified.ssid) == 0 &&
        strcmp(candidate.password, verified.password) == 0)
        return CredentialStorageResult::Success;

    // A write may have committed before readback failed. Restore the prior record.
    if (prior == CredentialStorageResult::CredentialsNotFound)
        clearCredential(WiFiCredentialsKey);
    else if (preferences.begin(_namespace, false))
    {
        if (preferences.putBytes(WiFiCredentialsKey, &previous, sizeof(previous)) != sizeof(previous))
            Serial.println("[CREDENTIALS] Wi-Fi rollback write failed");
        preferences.end();
    }
    return CredentialStorageResult::WriteFailed;
}

CredentialStorageResult
CredentialStorage::clearWiFiCredentials(const FlashWriteGuard* protection)
{
    if (!_available)
        return CredentialStorageResult::StorageUnavailable;

    FlashWriteGuard guard;
    if (!protectWrite(guard, protection))
        return CredentialStorageResult::RemoveFailed;

    return clearCredential(WiFiCredentialsKey);
}

CredentialStorageResult CredentialStorage::clearAdministratorCredentials(const FlashWriteGuard* protection)
{
    if (!_available)
        return CredentialStorageResult::StorageUnavailable;

    FlashWriteGuard guard;
    if (!protectWrite(guard, protection))
        return CredentialStorageResult::RemoveFailed;

    const std::lock_guard<std::mutex> lock(administratorMutex);
    for (const auto* key : AdministratorKeys)
    {
        const auto result = clearCredential(key);
        if (result != CredentialStorageResult::Success)
            return result;
    }
    const auto obsolete = clearCredential("administrator"); // Pre-acceptance Wokwi seed.
    return obsolete == CredentialStorageResult::Success ? clearCredential(AdministratorSlotKey) : obsolete;
}

CredentialStorageResult CredentialStorage::clearCredential(const char* key)
{
    if (!_available)
    {
        return CredentialStorageResult::StorageUnavailable;
    }

    nvs_handle_t handle;
    if (nvs_open(_namespace, NVS_READWRITE, &handle) != ESP_OK)
        return CredentialStorageResult::RemoveFailed;

    const auto result = nvs_erase_key(handle, key);
    const bool erased = result == ESP_ERR_NVS_NOT_FOUND ||
                        (result == ESP_OK && nvs_commit(handle) == ESP_OK);
    nvs_type_t type;
    const bool absent = erased && nvs_find_key(handle, key, &type) == ESP_ERR_NVS_NOT_FOUND;
    nvs_close(handle);
    return absent ? CredentialStorageResult::Success : CredentialStorageResult::RemoveFailed;
}

bool CredentialStorage::verifyAdministratorPassword(const uint8_t* password, size_t length,
                                                    bool* usedDefault) const
{
    if (usedDefault)
        *usedDefault = false;
    if (!_available || !password || !length || length > MaxAdministratorPassword)
        return false;

    AdministratorRecord record{};
    {
        const std::lock_guard<std::mutex> lock(administratorMutex);
        nvs_handle_t handle;
        if (nvs_open(_namespace, NVS_READONLY, &handle) != ESP_OK)
            return false;

        uint8_t slot = 0;
        const bool selected = readAdministratorSlot(handle, slot);
        if (selected && slot == DefaultAdministratorSlot)
        {
            nvs_close(handle);
            if (usedDefault)
                *usedDefault = true;
            return length == sizeof("admin") - 1 && mbedtls_ct_memcmp(password, "admin", length) == 0;
        }
        size_t size = sizeof(record);
        const auto result = selected ? nvs_get_blob(handle, AdministratorKeys[slot], &record, &size)
                                     : ESP_ERR_NVS_INVALID_STATE;
        nvs_close(handle);
        if (result != ESP_OK || size != sizeof(record) || record.version != AdministratorVersion)
            return false;
    }

    uint8_t verifier[sizeof(record.verifier)]{};
    const bool valid = deriveAdministratorVerifier(password, length, record, verifier) &&
        mbedtls_ct_memcmp(verifier, record.verifier, sizeof(verifier)) == 0;
    mbedtls_platform_zeroize(verifier, sizeof(verifier));
    return valid;
}

bool CredentialStorage::setAdministratorPassword(const uint8_t* password, size_t length,
                                                 const FlashWriteGuard* protection)
{
    // Configuration owner only. The runtime caller must have an active RNG
    // entropy source, such as the Wi-Fi radio used by the management interface.
    if (!_available || !password || !length || length > MaxAdministratorPassword)
        return false;
    for (size_t i = 0; i < length; ++i)
        if (password[i] < 32 || password[i] > 126)
            return false;

    AdministratorRecord record{};
    record.version = AdministratorVersion;
    esp_fill_random(record.salt, sizeof(record.salt));
#if MATRIX_CLOCK_HTTP
    const auto derivationStarted = esp_timer_get_time();
#endif
    const bool derived = deriveAdministratorVerifier(password, length, record, record.verifier);
#if MATRIX_CLOCK_HTTP
    Serial.printf("[REST-DEV] Password derivation=%lld us success=%u\r\n",
        static_cast<long long>(esp_timer_get_time() - derivationStarted), static_cast<unsigned>(derived));
#endif
    if (!derived)
        return false;

    FlashWriteGuard guard;
    if (!protectWrite(guard, protection))
        return false;

#if MATRIX_CLOCK_HTTP
    const auto nvsStarted = esp_timer_get_time();
#endif
    const std::lock_guard<std::mutex> lock(administratorMutex);
    nvs_handle_t handle;
    if (resetMarker() != ResetMarker::Clear || nvs_open(_namespace, NVS_READWRITE, &handle) != ESP_OK)
    {
#if MATRIX_CLOCK_HTTP
        Serial.printf("[REST-DEV] Password NVS open/reset check failed after %lld us\r\n",
            static_cast<long long>(esp_timer_get_time() - nvsStarted));
#endif
        return false;
    }

    uint8_t current = 0;
    bool saved = false;
    if (readAdministratorSlot(handle, current) &&
        (current != DefaultAdministratorSlot ||
         (nvs_set_u8(handle, AdministratorSlotKey, current) == ESP_OK && nvs_commit(handle) == ESP_OK)))
    {
        const uint8_t next = current == 1 ? 0 : 1;
        AdministratorRecord verified{};
        size_t size = sizeof(verified);
        // Commit and verify the inactive slot before selecting it.
        const bool staged = nvs_set_blob(handle, AdministratorKeys[next], &record, sizeof(record)) == ESP_OK &&
            nvs_commit(handle) == ESP_OK &&
            nvs_get_blob(handle, AdministratorKeys[next], &verified, &size) == ESP_OK &&
            size == sizeof(verified) && mbedtls_ct_memcmp(&record, &verified, sizeof(record)) == 0;
        if (staged)
        {
            saved = nvs_set_u8(handle, AdministratorSlotKey, next) == ESP_OK && nvs_commit(handle) == ESP_OK;
            if (!saved)
            {
                // NVS may have written the new value before reporting an error.
                if (nvs_set_u8(handle, AdministratorSlotKey, current) == ESP_OK)
                    nvs_commit(handle);
            }
        }
    }
    nvs_close(handle);
#if MATRIX_CLOCK_HTTP
    Serial.printf("[REST-DEV] Password NVS=%lld us saved=%u\r\n",
        static_cast<long long>(esp_timer_get_time() - nvsStarted), static_cast<unsigned>(saved));
#endif
    return saved;
}

ResetMarker CredentialStorage::resetMarker() const
{
    nvs_handle_t handle;
    if (!_available)
        return ResetMarker::Unavailable;
    const auto opened = nvs_open(_namespace, NVS_READONLY, &handle);
    if (opened == ESP_ERR_NVS_NOT_FOUND)
        return ResetMarker::Clear;
    if (opened != ESP_OK)
        return ResetMarker::Unavailable;

    uint8_t value = 0;
    const auto result = nvs_get_u8(handle, ResetMarkerKey, &value);
    nvs_close(handle);
    if (result == ESP_ERR_NVS_NOT_FOUND)
        return ResetMarker::Clear;
    return result == ESP_OK && value == 1 ? ResetMarker::Pending : ResetMarker::Unavailable;
}

bool CredentialStorage::setResetMarker(bool pending, const FlashWriteGuard* protection)
{
    if (!_available)
        return false;

    FlashWriteGuard guard;
    if (!protectWrite(guard, protection))
        return false;

    nvs_handle_t handle;
    if (nvs_open(_namespace, NVS_READWRITE, &handle) != ESP_OK)
        return false;

    auto result = pending ? nvs_set_u8(handle, ResetMarkerKey, 1)
                          : nvs_erase_key(handle, ResetMarkerKey);
    if (!pending && result == ESP_ERR_NVS_NOT_FOUND)
        result = ESP_OK;
    if (result == ESP_OK)
        result = nvs_commit(handle);
    nvs_close(handle);

    return result == ESP_OK && resetMarker() == (pending ? ResetMarker::Pending : ResetMarker::Clear);
}
