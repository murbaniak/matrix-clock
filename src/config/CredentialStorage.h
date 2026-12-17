#pragma once

#include <stdint.h>
#include <stddef.h>

struct WiFiCredentials;

enum class CredentialStorageResult : uint8_t
{
    Success = 0,
    StorageUnavailable,
    CredentialsNotFound,
    InvalidCredentials,
    ReadFailed,
    WriteFailed,
    RemoveFailed
};

enum class ResetMarker : uint8_t { Clear, Pending, Unavailable };

class CredentialStorage
{
public:

    CredentialStorage() = default;

    bool begin();

    bool isAvailable() const;

    CredentialStorageResult loadWiFiCredentials(
        WiFiCredentials& credentials
    );

    CredentialStorageResult saveWiFiCredentials(
        const WiFiCredentials& credentials
    );

    CredentialStorageResult clearWiFiCredentials();
    CredentialStorageResult clearAdministratorCredentials();
    bool verifyAdministratorPassword(const uint8_t* password, size_t length,
                                     bool* usedDefault = nullptr) const;
    bool setAdministratorPassword(const uint8_t* password, size_t length);
    static constexpr size_t MaxAdministratorPassword = 64;

    ResetMarker resetMarker() const;
    bool setResetMarker(bool pending);

private:

    static constexpr char Namespace[] = "credentials";
    static constexpr char WiFiCredentialsKey[] = "wifiCredentials";
    static constexpr char ResetMarkerKey[] = "resetPending";

    static constexpr const char* _namespace = Namespace;

    CredentialStorageResult clearCredential(const char* key);

    bool _available = false;
};
