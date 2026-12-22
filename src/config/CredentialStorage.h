#pragma once

#include <stdint.h>
#include <stddef.h>

struct WiFiCredentials;
class FlashWriteCoordinator;
class FlashWriteGuard;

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

    explicit CredentialStorage(FlashWriteCoordinator& flashWriteCoordinator);

    // Called by the application owner once the display task can service requests.
    void enableRuntimeWriteProtection();

    bool begin();

    bool isAvailable() const;

    CredentialStorageResult loadWiFiCredentials(
        WiFiCredentials& credentials
    );

    // A supplied guard must stay valid through the entire synchronous call.
    CredentialStorageResult saveWiFiCredentials(
        const WiFiCredentials& credentials, const FlashWriteGuard* protection = nullptr
    );

    CredentialStorageResult clearWiFiCredentials(const FlashWriteGuard* protection = nullptr);
    CredentialStorageResult clearAdministratorCredentials(const FlashWriteGuard* protection = nullptr);
    bool verifyAdministratorPassword(const uint8_t* password, size_t length,
                                     bool* usedDefault = nullptr) const;
    bool setAdministratorPassword(const uint8_t* password, size_t length,
                                  const FlashWriteGuard* protection = nullptr);
    static constexpr size_t MaxAdministratorPassword = 64;

    ResetMarker resetMarker() const;
    bool setResetMarker(bool pending, const FlashWriteGuard* protection = nullptr);

private:

    static constexpr char Namespace[] = "credentials";
    static constexpr char WiFiCredentialsKey[] = "wifiCredentials";
    static constexpr char ResetMarkerKey[] = "resetPending";

    static constexpr const char* _namespace = Namespace;

    bool protectWrite(FlashWriteGuard& acquired, const FlashWriteGuard* protection);
    CredentialStorageResult clearCredential(const char* key);

    FlashWriteCoordinator& _flashWriteCoordinator;
    bool _runtimeWriteProtection = false;
    bool _available = false;
};
