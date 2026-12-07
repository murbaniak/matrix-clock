#pragma once

#include "DiagnosticsConfig.h"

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

#if DIAGNOSTICS_LEVEL >= 1

    enum class DiagnosticNamespace : uint8_t
    {
        Test
    };

    explicit CredentialStorage(DiagnosticNamespace)
        : _namespace(TestNamespace)
    {
    }

#endif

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

#if DIAGNOSTICS_LEVEL >= 1

    static constexpr char TestNamespace[] = "credentialsTest";

    const char* const _namespace = Namespace;

#else

    static constexpr const char* _namespace = Namespace;

#endif

    CredentialStorageResult clearCredential(const char* key);

    bool _available = false;
};