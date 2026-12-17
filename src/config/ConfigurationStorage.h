#pragma once

#include <stddef.h>
#include <stdint.h>

struct ApplicationConfig;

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
    ConfigurationStorage() = default;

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

    ConfigurationStorageResult save(
        const char* path,
        const ApplicationConfig& configuration,
        const ViewRegistry& registry,
        ValidationResult& validation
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
        ValidationResult& validation);

    ConfigurationStorageResult saveConfiguration(
        const ApplicationConfig& configuration,
        const ViewRegistry& registry,
        ValidationResult& validation
    );

private:
    bool _available = false;
};
