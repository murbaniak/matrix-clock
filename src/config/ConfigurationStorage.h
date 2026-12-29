#pragma once

#include <stddef.h>
#include <stdint.h>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>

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
    struct SaveStatistics
    {
        uint64_t saveAttempts = 0;
        uint64_t successfulSaves = 0;
        uint64_t failedSaves = 0;
        // Durations are available once either completion counter is nonzero.
        uint64_t lastSaveDurationMs = 0;
        uint64_t averageSaveDurationMs = 0;
        uint64_t maxSaveDurationMs = 0;
        // Age is available once successfulSaves is nonzero.
        uint64_t lastSuccessfulSaveAgeMs = 0;
    };

    SaveStatistics saveStatistics() const;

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
    ConfigurationStorageResult saveConfigurationTransaction(
        const ApplicationConfig& configuration, const ViewRegistry& registry,
        ValidationResult& validation, const FlashWriteGuard* protection);
    bool protectWrite(FlashWriteGuard& acquired, const FlashWriteGuard* protection);

    FlashWriteCoordinator& _flashWriteCoordinator;
    bool _runtimeWriteProtection = false;
    bool _available = false;

    mutable portMUX_TYPE _saveStatisticsLock = portMUX_INITIALIZER_UNLOCKED;
    uint64_t _saveAttempts = 0;
    uint64_t _successfulSaves = 0;
    uint64_t _failedSaves = 0;
    uint64_t _totalSaveDurationUs = 0;
    uint64_t _lastSaveDurationUs = 0;
    uint64_t _maxSaveDurationUs = 0;
    uint64_t _lastSuccessfulSaveUs = 0;
};
