#pragma once

#include "DiagnosticsConfig.h"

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

#if DIAGNOSTICS_LEVEL >= 1

    enum class DiagnosticPaths : uint8_t
    {
        Test
    };

    explicit ConfigurationStorage(DiagnosticPaths)
        : _useTestPaths(true)
    {
    }

    static constexpr char TestPrimaryPath[] = "/config.test.json";
    static constexpr char TestBackupPath[] = "/config.test.backup.json";
    static constexpr char TestTemporaryPath[] = "/config.test.tmp.json";

    static bool testBoundedPrintBuffer();

    bool testTemporaryConfiguration(
        const ViewRegistry& registry
    );

#if DIAGNOSTICS_LEVEL >= 2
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
#if DIAGNOSTICS_LEVEL >= 1
    bool _useTestPaths = false;
#endif
    bool _available = false;
};
