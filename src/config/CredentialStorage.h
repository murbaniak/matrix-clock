#pragma once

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

class CredentialStorage
{
public:

    CredentialStorage() = default;

#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS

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

private:

    static constexpr char Namespace[] = "credentials";
    static constexpr char WiFiCredentialsKey[] = "wifiCredentials";

#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS

    static constexpr char TestNamespace[] = "credentialsTest";

    const char* const _namespace = Namespace;

#else

    static constexpr const char* _namespace = Namespace;

#endif

    bool _available = false;
};