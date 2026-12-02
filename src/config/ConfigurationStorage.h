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

    OutOfMemory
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

    #if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS

        static bool testBoundedPrintBuffer();

    #endif    

private:
    bool _available = false;
};
