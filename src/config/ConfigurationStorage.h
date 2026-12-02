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
        ValidationResult& validation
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
        ValidationResult& validation
    );

    ConfigurationStorageResult saveConfiguration(
        const ApplicationConfig& configuration,
        const ViewRegistry& registry,
        ValidationResult& validation
    );

#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS

    static bool testBoundedPrintBuffer();

    bool testTemporaryConfiguration(
        const ViewRegistry& registry
    );

    bool testConfigurationRecovery(
        const ViewRegistry& registry
    );

    bool testSafeConfigurationSave(
        const ViewRegistry& registry
    );        

    bool testUnsupportedSchemaProtection(
        const ViewRegistry& registry
    );    

    bool testConfigurationFailureScenarios(
        const ViewRegistry& registry
    );    

    #if defined(ENABLE_STRESS_TESTS) && ENABLE_STRESS_TESTS    
    ConfigurationStorageResult saveConfigurationForTest(
        const char* primaryPath,
        const char* backupPath,
        const char* temporaryPath,
        const ApplicationConfig& configuration,
        const ViewRegistry& registry,
        ValidationResult& validation
    );

    ConfigurationStorageResult loadConfigurationForTest(
        const char* primaryPath,
        const char* backupPath,
        ApplicationConfig& configuration,
        const ViewRegistry& registry,
        ValidationResult& validation
    );
    #endif    
#endif    

private:
    bool _available = false;
};
