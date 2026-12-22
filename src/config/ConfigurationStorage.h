#pragma once

#include <stddef.h>
#include <stdint.h>

struct ApplicationConfig;

class FlashWriteCoordinator;
class FlashWriteGuard;
class ValidationResult;
class ViewRegistry;

enum class ConfigurationStorageResult : uint8_t
{
    Success = 0,
    StorageUnavailable,
    InvalidPath,
    FileNotFound,
    FileOpenFailed,
    EmptyFile,
    FileTooLarge,
    DeserializationFailed,
    ValidationFailed,
    SerializationFailed,
    FileWriteFailed,
    OutOfMemory,
    FileRemoveFailed,
    FileRenameFailed,
    VerificationFailed,
    RecoveryRequired,
    FileReadFailed
};

class ConfigurationStorage
{
public:
    explicit ConfigurationStorage(FlashWriteCoordinator& flashWriteCoordinator);

    // Called by the application owner once the display task can service requests.
    void enableRuntimeWriteProtection();

    bool begin();

    bool isAvailable() const;

    size_t getTotalBytes() const;
    size_t getUsedBytes() const;
    size_t getFreeBytes() const;

    ConfigurationStorageResult load(
        const char* path,
        ApplicationConfig& configuration,
        const ViewRegistry& registry,
        ValidationResult& validation,
        bool* migrated = nullptr,
        uint16_t* sourceVersion = nullptr
    );

    // A supplied guard must stay valid through the entire synchronous call.
    ConfigurationStorageResult save(
        const char* path,
        const ApplicationConfig& configuration,
        const ViewRegistry& registry,
        ValidationResult& validation,
        const FlashWriteGuard* protection = nullptr
    );

    ConfigurationStorageResult loadConfiguration(
        ApplicationConfig& configuration,
        const ViewRegistry& registry,
        ValidationResult& validation,
        bool* migrated = nullptr,
        uint16_t* sourceVersion = nullptr
    );

    ConfigurationStorageResult restoreFactoryConfiguration(
        const ApplicationConfig& configuration, const ViewRegistry& registry,
        ValidationResult& validation, const FlashWriteGuard* protection = nullptr);

    ConfigurationStorageResult saveConfiguration(
        const ApplicationConfig& configuration,
        const ViewRegistry& registry,
        ValidationResult& validation,
        const FlashWriteGuard* protection = nullptr
    );

private:
    bool protectWrite(FlashWriteGuard& acquired, const FlashWriteGuard* protection);

    FlashWriteCoordinator& _flashWriteCoordinator;
    bool _runtimeWriteProtection = false;
    bool _available = false;
};
