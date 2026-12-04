#pragma once

#include "DiagnosticsConfig.h"

#include <stdint.h>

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

    bool _available = false;
};