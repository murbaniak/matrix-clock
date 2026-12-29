#include "ConfigurationStorage.h"
#include "../core/FlashWriteCoordinator.h"

#include "ApplicationConfig.h"
#include "ConfigurationLimits.h"
#include "ConfigurationHeapDiagnostics.h"
#include "ConfigurationSerializer.h"
#include "ConfigurationValidator.h"
#include "ValidationResult.h"

#include <Arduino.h>
#include <algorithm>
#include <LittleFS.h>
#include <esp_timer.h>

#include <memory>
#include <new>
#include <string.h>

namespace
{

    constexpr char PrimaryConfigurationPath[] =
    "/config.json";

    constexpr char BackupConfigurationPath[] =
        "/config.backup.json";

    constexpr char TemporaryConfigurationPath[] =
        "/config.tmp.json";

    // Bound file reads to the size checked at open. Buffer short chunks so
    // ArduinoJson's single-byte reads never require a heap-sized file copy.
    class BufferedConfigurationInput final : public Stream
    {
    public:
        static constexpr size_t BufferSize = 256;

        BufferedConfigurationInput(File& file, size_t size) : _file(file), _remaining(size) {}

        int available() override { return static_cast<int>(_remaining + _count - _offset); }
        int peek() override { return refill() ? _buffer[_offset] : -1; }
        int read() override
        {
            const int byte = peek();
            if (byte >= 0)
                ++_offset;
            return byte;
        }

        size_t readBytes(char* output, size_t length) override
        {
            size_t copied = 0;
            while (copied < length && refill())
            {
                const size_t count = std::min(length - copied, _count - _offset);
                memcpy(output + copied, _buffer + _offset, count);
                _offset += count;
                copied += count;
            }
            return copied;
        }

        size_t write(uint8_t) override { return 0; }

        bool finish()
        {
            // Preserve full-file read error detection even if parsing stopped early.
            do { _offset = _count; } while (refill());
            return !_failed && _remaining == 0;
        }

    private:
        bool refill()
        {
            if (_offset < _count)
                return true;
            if (_failed || !_remaining)
                return false;
            const size_t requested = std::min(_remaining, sizeof(_buffer));
            _count = _file.read(_buffer, requested);
            _offset = 0;
            if (_count != requested)
            {
                _failed = true;
                _count = 0;
                return false;
            }
            _remaining -= _count;
            return true;
        }

        File& _file;
        size_t _remaining;
        size_t _count = 0;
        size_t _offset = 0;
        bool _failed = false;
        uint8_t _buffer[BufferSize];
    };

    bool isValidPath(const char* path)
    {
        if (path == nullptr)
        {
            return false;
        }

        // LittleFS paths must be absolute.
        // A root directory is not a valid file path.

        if (path[0] != '/' || path[1] == '\0')
        {
            return false;
        }

        // Configuration files are stored in the
        // root directory. Subdirectories are not
        // required by the current storage design.

        if (strchr(path + 1, '/') != nullptr)
        {
            return false;
        }

        if (
            strcmp(path, "/.") == 0 ||
            strcmp(path, "/..") == 0
        )
        {
            return false;
        }

        return true;
    }

    bool containsOutOfMemoryError(
        const ValidationResult& validation)
    {
        for (
            size_t i = 0;
            i < validation.errorCount();
            ++i
        )
        {
            const ValidationError* error =
                validation.getError(i);

            if (
                error != nullptr &&
                error->code == ValidationErrorCode::OutOfMemory
            )
            {
                return true;
            }
        }

        return false;
    }

    class BoundedPrintBuffer final : public Print
    {
    public:
        void allocate(size_t capacity)
        {
            _buffer.reset(new (std::nothrow) uint8_t[capacity]);
            _capacity = capacity;
        }

        void release()
        {
            _buffer.reset();
        }

        bool isReady() const
        {
            return static_cast<bool>(_buffer);
        }

        const uint8_t* data() const
        {
            return _buffer.get();
        }

        size_t size() const
        {
            return _size;
        }

        size_t write(uint8_t value) override
        {
            return write(&value, 1);
        }

        size_t write(
            const uint8_t* buffer,
            size_t size) override
        {
            if (size == 0)
            {
                return 0;
            }

            if (!_buffer || buffer == nullptr)
            {
                setWriteError();
                return 0;
            }

            if (_overflowed)
            {
                return 0;
            }

            if (size > _capacity - _size)
            {
                _overflowed = true;

                setWriteError();

                return 0;
            }

            memcpy(
                _buffer.get() + _size,
                buffer,
                size
            );

            _size += size;

            return size;
        }

    private:
        std::unique_ptr<uint8_t[]> _buffer;

        size_t _capacity = 0;
        size_t _size = 0;

        bool _overflowed = false;
    };

    // Compare the canonical bytes as ArduinoJson emits them. Count the
    // writes even after a mismatch so short, long and changed output all
    // produce VerificationFailed rather than a spurious write error.
    class ComparingPrint final : public Print
    {
    public:
        explicit ComparingPrint(const BoundedPrintBuffer& expected)
            : _expected(expected)
        {
        }

        size_t write(uint8_t value) override
        {
            return write(&value, 1);
        }

        size_t write(const uint8_t* bytes, size_t size) override
        {
            if (_matches &&
                (size > _expected.size() - _size ||
                 memcmp(_expected.data() + _size, bytes, size) != 0))
            {
                _matches = false;
            }
            _size += size;
            return size;
        }

        bool matches() const
        {
            return _matches && _size == _expected.size();
        }

    private:
        const BoundedPrintBuffer& _expected;
        size_t _size = 0;
        bool _matches = true;
    };

    ConfigurationStorageResult serializeConfiguration(
        const ApplicationConfig& config,
        bool pretty,
        BoundedPrintBuffer& output)
    {
        ConfigurationHeapAllocator allocator(pretty ? "save JSON" : "verification expected JSON");
        JsonDocument document(&allocator);
        if (!ConfigurationSerializer::buildDocument(config, document))
            return ConfigurationStorageResult::SerializationFailed;

        const size_t size = pretty ? measureJsonPretty(document) : measureJson(document);
        if (size > ConfigurationLimits::MaxConfigurationFileSize)
            return ConfigurationStorageResult::FileTooLarge;

        output.allocate(size);
        if (!output.isReady())
        {
            logConfigurationAllocationFailure("serialization bytes", size);
            return ConfigurationStorageResult::OutOfMemory;
        }

        const size_t written = pretty
            ? serializeJsonPretty(document, output)
            : serializeJson(document, output);
        return written == size && written != 0 && output.getWriteError() == 0
            ? ConfigurationStorageResult::Success
            : ConfigurationStorageResult::SerializationFailed;
    }

    ConfigurationStorageResult compareConfigurations(
        const ApplicationConfig& expected,
        const ApplicationConfig& actual)
    {
        BoundedPrintBuffer expectedBuffer;
        const auto result = serializeConfiguration(expected, false, expectedBuffer);
        if (result != ConfigurationStorageResult::Success)
            return result;

        ConfigurationHeapAllocator allocator("verification actual JSON");
        JsonDocument document(&allocator);
        if (!ConfigurationSerializer::buildDocument(actual, document))
            return ConfigurationStorageResult::SerializationFailed;

        const size_t size = measureJson(document);
        if (size > ConfigurationLimits::MaxConfigurationFileSize)
            return ConfigurationStorageResult::FileTooLarge;
        if (size != expectedBuffer.size())
            return ConfigurationStorageResult::VerificationFailed;

        ComparingPrint comparison(expectedBuffer);
        if (serializeJson(document, comparison) != size)
            return ConfigurationStorageResult::SerializationFailed;

        return comparison.matches()
            ? ConfigurationStorageResult::Success
            : ConfigurationStorageResult::VerificationFailed;
    }

    ConfigurationStorageResult loadFromPath(
        const ConfigurationStorage& storage, const char* path,
        ApplicationConfig& configuration, const ViewRegistry& registry,
        ValidationResult& validation, bool disposable,
        bool* migrated = nullptr, uint16_t* sourceVersion = nullptr);

    ConfigurationStorageResult saveToPath(
        const ConfigurationStorage& storage, const char* path,
        const ApplicationConfig& configuration, const ViewRegistry& registry,
        ValidationResult& validation, bool staging);

    ConfigurationStorageResult prepareTemporaryConfiguration(
        ConfigurationStorage& storage,
        const char* path,
        const ApplicationConfig& configuration,
        const ViewRegistry& registry,
        ValidationResult& validation)
    {
        const ConfigurationStorageResult saveResult =
            saveToPath(storage, path, configuration, registry, validation, true);

        if (saveResult != ConfigurationStorageResult::Success)
        {
            return saveResult;
        }

        std::unique_ptr<ApplicationConfig> restored(
            new (std::nothrow) ApplicationConfig{}
        );

        if (!restored)
        {
            logConfigurationAllocationFailure("verify staged config", sizeof(ApplicationConfig));
            return ConfigurationStorageResult::OutOfMemory;
        }

        const ConfigurationStorageResult loadResult =
            loadFromPath(storage, path, *restored, registry, validation, true);

        if (loadResult ==
                ConfigurationStorageResult::OutOfMemory ||
            loadResult ==
                ConfigurationStorageResult::FileReadFailed)
        {
            return loadResult;
        }

        if (loadResult != ConfigurationStorageResult::Success)
        {
            return ConfigurationStorageResult::VerificationFailed;
        }

        const auto comparison = compareConfigurations(
            configuration,
            *restored
        );
#if MATRIX_FLASH_PROTECTION_TRACE
        FlashProtectionTrace::storage(FlashProtectionTrace::Kind::StageVerified,
                                      static_cast<uint32_t>(comparison));
#endif
        return comparison;
    }

    bool containsUnsupportedSchemaError(
        const ValidationResult& validation)
    {
        for (size_t i = 0; i < validation.errorCount(); ++i)
        {
            const ValidationError* error =
                validation.getError(i);

            if (error != nullptr &&
                error->code ==
                    ValidationErrorCode::UnsupportedSchemaVersion)
            {
                return true;
            }
        }

        return false;
    }

    bool isProtectedConfiguration(
        ConfigurationStorageResult storageResult,
        const ValidationResult& validation)
    {
        // An oversized file cannot be inspected safely.
        // It may belong to a future schema version.

        if (storageResult ==
            ConfigurationStorageResult::FileTooLarge)
        {
            return true;
        }

        // Explicitly unsupported schema versions.

        if (containsUnsupportedSchemaError(validation))
        {
            return true;
        }

        // A document exceeding the parser nesting limit
        // may belong to a future configuration format.

        for (size_t i = 0;
            i < validation.errorCount();
            ++i)
        {
            const ValidationError* error =
                validation.getError(i);

            if (error != nullptr &&
                error->code ==
                    ValidationErrorCode::JsonNestingLimitExceeded)
            {
                return true;
            }
        }

        return false;
    }    

    bool isRejectedConfiguration(
        ConfigurationStorageResult result)
    {
        switch (result)
        {
            case ConfigurationStorageResult::EmptyFile:
            case ConfigurationStorageResult::FileTooLarge:
            case ConfigurationStorageResult::DeserializationFailed:
            case ConfigurationStorageResult::ValidationFailed:
                return true;

            default:
                return false;
        }
    }

    ConfigurationStorageResult saveConfigurationSafely(
        ConfigurationStorage& storage,
        const char* primaryPath,
        const char* backupPath,
        const char* temporaryPath,
        const ApplicationConfig& configuration,
        const ViewRegistry& registry,
        ValidationResult& validation)
    {
        validation.clear();

        if (!storage.isAvailable())
        {
            return ConfigurationStorageResult::StorageUnavailable;
        }

        // Validate the candidate before inspecting or
        // modifying any existing configuration files.

        ConfigurationValidator::validate(
            configuration,
            registry,
            validation
        );

        if (!validation.isValid())
        {
            return ConfigurationStorageResult::ValidationFailed;
        }

        std::unique_ptr<ApplicationConfig> inspected(
            new (std::nothrow) ApplicationConfig{}
        );

        if (!inspected)
        {
            logConfigurationAllocationFailure("inspect committed config", sizeof(ApplicationConfig));
            return ConfigurationStorageResult::OutOfMemory;
        }

        // ----------------------------------------
        // Inspect primary configuration.
        // ----------------------------------------

        const ConfigurationStorageResult primaryResult =
            loadFromPath(storage, primaryPath, *inspected, registry, validation, true);

        if (isProtectedConfiguration(
                primaryResult,
                validation))
        {
            return ConfigurationStorageResult::RecoveryRequired;
        }

        const bool primaryValid =
            primaryResult ==
                ConfigurationStorageResult::Success;

        const bool primaryMissing =
            primaryResult ==
                ConfigurationStorageResult::FileNotFound;

        if (!primaryValid &&
            !primaryMissing &&
            !isRejectedConfiguration(primaryResult))
        {
            return primaryResult;
        }

        // ----------------------------------------
        // Inspect backup configuration.
        // ----------------------------------------

        const ConfigurationStorageResult backupResult =
            loadFromPath(storage, backupPath, *inspected, registry, validation, true);

        if (isProtectedConfiguration(
                backupResult,
                validation))
        {
            return ConfigurationStorageResult::RecoveryRequired;
        }

        const bool backupValid =
            backupResult ==
                ConfigurationStorageResult::Success;

        const bool backupMissing =
            backupResult ==
                ConfigurationStorageResult::FileNotFound;

        if (!backupValid &&
            !backupMissing &&
            !isRejectedConfiguration(backupResult))
        {
            return backupResult;
        }

        // Do not replace existing committed files when
        // neither contains a valid configuration.
        //
        // Both missing is the legitimate first-save case.

        if (!primaryValid &&
            !backupValid &&
            !(primaryMissing && backupMissing))
        {
            return ConfigurationStorageResult::RecoveryRequired;
        }

        // Inspection is complete. Release the temporary
        // configuration object before preparing the candidate.

        inspected.reset();

        // ----------------------------------------
        // Prepare and verify temporary configuration.
        // ----------------------------------------

        const ConfigurationStorageResult prepareResult =
            prepareTemporaryConfiguration(
                storage,
                temporaryPath,
                configuration,
                registry,
                validation
            );

        if (prepareResult !=
            ConfigurationStorageResult::Success)
        {
            return prepareResult;
        }

        // ----------------------------------------
        // Rotate committed configuration files.
        // ----------------------------------------

        if (primaryValid)
        {
            // The primary is valid, so it is safe to
            // remove the previous backup.

            if (!backupMissing)
            {
                if (!LittleFS.remove(backupPath))
                {
                    return ConfigurationStorageResult::FileRemoveFailed;
                }
            }

            // Preserve the current committed configuration
            // as the new backup.

            if (!LittleFS.rename(
                    primaryPath,
                    backupPath))
            {
                return ConfigurationStorageResult::FileRenameFailed;
            }
        }
        else if (!primaryMissing)
        {
            // The primary is invalid but the backup is valid.
            // Remove the invalid primary without replacing
            // the valid backup.

            if (!LittleFS.remove(primaryPath))
            {
                return ConfigurationStorageResult::FileRemoveFailed;
            }
        }

        // ----------------------------------------
        // Commit the verified temporary configuration.
        // ----------------------------------------

#if MATRIX_FLASH_PROTECTION_TRACE
        FlashProtectionTrace::storage(FlashProtectionTrace::Kind::Rotated);
#endif
        if (!LittleFS.rename(
                temporaryPath,
                primaryPath))
        {
            return ConfigurationStorageResult::FileRenameFailed;
        }

#if MATRIX_FLASH_PROTECTION_TRACE
        FlashProtectionTrace::storage(FlashProtectionTrace::Kind::Renamed);
#endif
        validation.clear();

        return ConfigurationStorageResult::Success;
    }
    ConfigurationStorageResult loadConfigurationWithRecovery(
        ConfigurationStorage& storage,
        const char* primaryPath,
        const char* backupPath,
        ApplicationConfig& configuration,
        const ViewRegistry& registry,
        ValidationResult& validation,
        bool* migrated = nullptr, uint16_t* sourceVersion = nullptr)
    {
        validation.clear();

        if (!storage.isAvailable())
        {
            return ConfigurationStorageResult::StorageUnavailable;
        }

        // Always prefer the primary configuration.

        const ConfigurationStorageResult primaryResult =
            storage.load(
                primaryPath,
                configuration,
                registry,
                validation, migrated, sourceVersion
            );

        if (primaryResult == ConfigurationStorageResult::Success)
        {
            Serial.println(
                "[STORAGE] Configuration loaded from primary"
            );

            return ConfigurationStorageResult::Success;
        }

        Serial.printf(
            "[STORAGE] Primary configuration unavailable, result: %u\r\n",
            static_cast<unsigned>(primaryResult)
        );

        // Attempt recovery from the previous committed
        // configuration.

        const ConfigurationStorageResult backupResult =
            storage.load(
                backupPath,
                configuration,
                registry,
                validation, migrated, sourceVersion
            );

        if (backupResult == ConfigurationStorageResult::Success)
        {
            Serial.println(
                "[STORAGE] Configuration recovered from backup"
            );

            return ConfigurationStorageResult::Success;
        }

        Serial.printf(
            "[STORAGE] Backup configuration unavailable, result: %u\r\n",
            static_cast<unsigned>(backupResult)
        );

        // Neither committed file exists.
        // ConfigurationManager will handle first-boot defaults.

        if (primaryResult == ConfigurationStorageResult::FileNotFound &&
            backupResult == ConfigurationStorageResult::FileNotFound)
        {
            Serial.println(
                "[STORAGE] No committed configuration found"
            );

            return ConfigurationStorageResult::FileNotFound;
        }

        // Preserve operational failure results rather than
        // treating them as configuration corruption.

        if (primaryResult != ConfigurationStorageResult::FileNotFound &&
            !isRejectedConfiguration(primaryResult))
        {
            // Restore validation details for the selected
            // result without allocating another ValidationResult.

            validation.clear();

            return primaryResult;
        }

        if (backupResult != ConfigurationStorageResult::FileNotFound &&
            !isRejectedConfiguration(backupResult))
        {
            return backupResult;
        }

        // Neither committed configuration is usable.
        // Preserve the primary validation details when the
        // backup is missing.

        if (backupResult == ConfigurationStorageResult::FileNotFound &&
            isRejectedConfiguration(primaryResult))
        {
            // The backup load cleared the previous validation
            // errors. Reinspect the primary to restore them.

            const ConfigurationStorageResult result =
                storage.load(
                    primaryPath,
                    configuration,
                    registry,
                    validation, migrated, sourceVersion
                );

            if (result == ConfigurationStorageResult::Success)
            {
                return ConfigurationStorageResult::Success;
            }

            if (!isRejectedConfiguration(result))
            {
                return result;
            }
        }

        Serial.println(
            "[STORAGE] No valid committed configuration; recovery required"
        );

        return ConfigurationStorageResult::RecoveryRequired;
    }

}

ConfigurationStorage::ConfigurationStorage(FlashWriteCoordinator& flashWriteCoordinator)
    : _flashWriteCoordinator(flashWriteCoordinator)
{
}

void ConfigurationStorage::enableRuntimeWriteProtection()
{
    _runtimeWriteProtection = true;
}

bool ConfigurationStorage::protectWrite(FlashWriteGuard& acquired, const FlashWriteGuard* protection)
{
    if (protection)
        return _flashWriteCoordinator.protects(*protection);

    if (!_runtimeWriteProtection)
        return true;

    acquired = _flashWriteCoordinator.acquire();
    return static_cast<bool>(acquired);
}

bool ConfigurationStorage::begin()
{
    if (_available)
    {
        return true;
    }

    FlashWriteGuard guard;
    if (!protectWrite(guard, nullptr))
        return false;

    Serial.println(
        "[STORAGE] Mounting LittleFS..."
    );

    // Never format automatically.

    if (!LittleFS.begin(false))
    {
        Serial.println(
            "[STORAGE] LittleFS mount failed"
        );

        Serial.println(
            "[STORAGE] Persistent storage unavailable"
        );

        return false;
    }

    _available = true;

    Serial.println(
        "[STORAGE] LittleFS mounted successfully"
    );

    Serial.printf(
        "[STORAGE] Total: %u bytes\r\n",
        static_cast<unsigned>(getTotalBytes())
    );

    Serial.printf(
        "[STORAGE] Used:  %u bytes\r\n",
        static_cast<unsigned>(getUsedBytes())
    );

    Serial.printf(
        "[STORAGE] Free:  %u bytes\r\n",
        static_cast<unsigned>(getFreeBytes())
    );

    return true;
}

bool ConfigurationStorage::isAvailable() const
{
    return _available;
}

size_t ConfigurationStorage::getTotalBytes() const
{
    if (!_available)
    {
        return 0;
    }

    return LittleFS.totalBytes();
}

size_t ConfigurationStorage::getUsedBytes() const
{
    if (!_available)
    {
        return 0;
    }

    return LittleFS.usedBytes();
}

size_t ConfigurationStorage::getFreeBytes() const
{
    if (!_available)
    {
        return 0;
    }

    const size_t total = getTotalBytes();
    const size_t used = getUsedBytes();

    return used <= total
        ? total - used
        : 0;
}

namespace
{
ConfigurationStorageResult loadFromPath(
    const ConfigurationStorage& storage, const char* path,
    ApplicationConfig& configuration, const ViewRegistry& registry,
    ValidationResult& validation, bool disposable,
    bool* migrated, uint16_t* sourceVersion)
{
    validation.clear();

    if (!storage.isAvailable())
    {
        return ConfigurationStorageResult::StorageUnavailable;
    }

    if (!isValidPath(path))
    {
        return ConfigurationStorageResult::InvalidPath;
    }

    if (!LittleFS.exists(path))
    {
        return ConfigurationStorageResult::FileNotFound;
    }

    File file = LittleFS.open(
        path,
        FILE_READ
    );

    if (!file)
    {
        return ConfigurationStorageResult::FileOpenFailed;
    }

    if (file.isDirectory())
    {
        file.close();

        return ConfigurationStorageResult::InvalidPath;
    }

    // ----------------------------------------
    // Validate configuration file size.
    // ----------------------------------------

    const size_t fileSize = file.size();

    if (fileSize == 0)
    {
        file.close();

        return ConfigurationStorageResult::EmptyFile;
    }

    if (fileSize >
        ConfigurationLimits::MaxConfigurationFileSize)
    {
        file.close();

        return ConfigurationStorageResult::FileTooLarge;
    }

    std::unique_ptr<ApplicationConfig> ownedCandidate;
    if (disposable)
    {
        // Inspection reuses this storage across files. Start each decode with
        // the same defaults as a freshly allocated candidate.
        configuration.~ApplicationConfig();
        new (&configuration) ApplicationConfig{};
    }
    else
    {
        ownedCandidate.reset(new (std::nothrow) ApplicationConfig{});
        if (!ownedCandidate)
        {
            logConfigurationAllocationFailure("load candidate", sizeof(ApplicationConfig));
            return ConfigurationStorageResult::OutOfMemory;
        }
    }
    ApplicationConfig& candidate = disposable ? configuration : *ownedCandidate;

    bool legacy = false;
    uint16_t version = 0;
    // Limit the VFS stdio buffer as well. If the platform cannot resize
    // it, streaming still avoids the full-file allocation.
    file.setBufferSize(BufferedConfigurationInput::BufferSize);
    BufferedConfigurationInput input(file, fileSize);
    const bool deserialized = ConfigurationSerializer::deserializeScratch(
        input, candidate, validation, &legacy, &version);
    const bool completeRead = input.finish() && file.position() == fileSize && file.size() == fileSize;
    file.close();
    if (!completeRead)
    {
        // An incomplete file must not be classified using partial parser errors.
        validation.clear();
        return ConfigurationStorageResult::FileReadFailed;
    }

    if (!deserialized)
    {
        if (containsOutOfMemoryError(validation))
        {
            return ConfigurationStorageResult::OutOfMemory;
        }

        return ConfigurationStorageResult::DeserializationFailed;
    }

    // ----------------------------------------
    // Perform semantic validation.
    // ----------------------------------------

    ConfigurationValidator::validate(candidate, registry, validation);

    if (!validation.isValid())
    {
        return ConfigurationStorageResult::ValidationFailed;
    }

    // ----------------------------------------
    // Commit only after successful validation.
    // ----------------------------------------

    if (ownedCandidate)
        configuration = candidate;
    if (migrated)
        *migrated = legacy;
    if (sourceVersion)
        *sourceVersion = version;

    return ConfigurationStorageResult::Success;
}

class BufferedConfigurationOutput final : public Print
{
public:
    BufferedConfigurationOutput(File& file, size_t limit)
        : _file(file), _limit(limit) {}

    size_t write(uint8_t byte) override { return write(&byte, 1); }

    size_t write(const uint8_t* bytes, size_t size) override
    {
        if (getWriteError() || size > _limit - _accepted)
        {
            setWriteError();
            return 0;
        }

        size_t copied = 0;
        while (copied < size)
        {
            const size_t count = std::min(size - copied, sizeof(_buffer) - _used);
            memcpy(_buffer + _used, bytes + copied, count);
            _used += count;
            copied += count;
            _accepted += count;
            if (_used == sizeof(_buffer) && !drain())
                return 0;
        }
        return copied;
    }

    bool finish()
    {
        return !getWriteError() && _accepted == _limit && drain();
    }

    bool fileFailed() const { return _fileFailed; }

private:
    bool drain()
    {
        if (_used && _file.write(_buffer, _used) != _used)
        {
            _fileFailed = true;
            setWriteError();
            return false;
        }
        _used = 0;
        return true;
    }

    File& _file;
    size_t _limit;
    size_t _accepted = 0;
    size_t _used = 0;
    bool _fileFailed = false;
    uint8_t _buffer[256];
};

ConfigurationStorageResult openForSave(const char* path, File& file)
{
    if (LittleFS.exists(path))
    {
        File existing = LittleFS.open(path, FILE_READ);
        if (!existing)
            return ConfigurationStorageResult::FileOpenFailed;

        const bool isDirectory = existing.isDirectory();
        existing.close();
        if (isDirectory)
            return ConfigurationStorageResult::InvalidPath;
    }

    file = LittleFS.open(path, FILE_WRITE);
    return file ? ConfigurationStorageResult::Success
                : ConfigurationStorageResult::FileOpenFailed;
}

ConfigurationStorageResult writeStagedConfiguration(
    const char* path, const ApplicationConfig& configuration,
    File& file, size_t& expectedSize)
{
    ConfigurationHeapAllocator allocator("save JSON");
    JsonDocument document(&allocator);
    if (!ConfigurationSerializer::buildDocument(configuration, document))
        return ConfigurationStorageResult::SerializationFailed;

    expectedSize = measureJsonPretty(document);
    if (expectedSize > ConfigurationLimits::MaxConfigurationFileSize)
        return ConfigurationStorageResult::FileTooLarge;
    if (!expectedSize)
        return ConfigurationStorageResult::SerializationFailed;

    const auto opened = openForSave(path, file);
    if (opened != ConfigurationStorageResult::Success)
        return opened;

    BufferedConfigurationOutput output(file, expectedSize);
    const size_t written = serializeJsonPretty(document, output);
    const bool complete = written == expectedSize && output.finish();
    if (output.fileFailed())
        return ConfigurationStorageResult::FileWriteFailed;
    return complete ? ConfigurationStorageResult::Success
                    : ConfigurationStorageResult::SerializationFailed;
}

ConfigurationStorageResult saveToPath(
    const ConfigurationStorage& storage, const char* path,
    const ApplicationConfig& configuration, const ViewRegistry& registry,
    ValidationResult& validation, bool staging)
{
    validation.clear();
    if (!storage.isAvailable())
        return ConfigurationStorageResult::StorageUnavailable;
    if (!isValidPath(path))
        return ConfigurationStorageResult::InvalidPath;

    ConfigurationValidator::validate(configuration, registry, validation);
    if (!validation.isValid())
        return ConfigurationStorageResult::ValidationFailed;

    File file;
    size_t expectedSize = 0;
    auto result = ConfigurationStorageResult::Success;
    if (staging)
    {
        result = writeStagedConfiguration(path, configuration, file, expectedSize);
        if (!file)
            return result;
    }
    else
    {
        // FILE_WRITE may truncate an existing file. Complete serialization first.
        BoundedPrintBuffer buffer;
        result = serializeConfiguration(configuration, true, buffer);
        if (result != ConfigurationStorageResult::Success)
            return result;

        result = openForSave(path, file);
        if (result != ConfigurationStorageResult::Success)
            return result;

        expectedSize = buffer.size();
        const size_t written = file.write(buffer.data(), expectedSize);
        buffer.release();
        if (written != expectedSize)
            result = ConfigurationStorageResult::FileWriteFailed;
    }

    file.flush();
    const bool writeError = file.getWriteError() != 0;
    file.close();
    if (writeError)
        return ConfigurationStorageResult::FileWriteFailed;
    if (result != ConfigurationStorageResult::Success)
        return result;

#if MATRIX_FLASH_PROTECTION_TRACE
    if (staging)
        FlashProtectionTrace::storage(FlashProtectionTrace::Kind::TempWritten, expectedSize);
#endif
    File verification = LittleFS.open(path, FILE_READ);
    if (!verification)
        return ConfigurationStorageResult::FileOpenFailed;

    const bool validFile = !verification.isDirectory() &&
                           verification.size() == expectedSize;
    verification.close();
    return validFile ? ConfigurationStorageResult::Success
                     : ConfigurationStorageResult::FileWriteFailed;
}
}

#if MATRIX_FLASH_PROTECTION_TRACE
namespace
{
    class FileTransactionTrace
    {
    public:
        FileTransactionTrace()
        {
            FlashProtectionTrace::storage(FlashProtectionTrace::Kind::FsBegin);
        }

        ~FileTransactionTrace()
        {
            FlashProtectionTrace::storage(FlashProtectionTrace::Kind::FsEnd);
        }
    };
}
#endif

ConfigurationStorageResult ConfigurationStorage::load(
    const char* path, ApplicationConfig& configuration, const ViewRegistry& registry,
    ValidationResult& validation, bool* migrated, uint16_t* sourceVersion)
{
    return loadFromPath(*this, path, configuration, registry, validation, false,
                        migrated, sourceVersion);
}

ConfigurationStorageResult ConfigurationStorage::save(
    const char* path, const ApplicationConfig& configuration,
    const ViewRegistry& registry, ValidationResult& validation,
    const FlashWriteGuard* protection)
{
    if (!_available)
        return ConfigurationStorageResult::StorageUnavailable;

    FlashWriteGuard guard;
    if (!protectWrite(guard, protection))
        return ConfigurationStorageResult::FileWriteFailed;

#if MATRIX_FLASH_PROTECTION_TRACE
    FileTransactionTrace transactionTrace;
#endif
    return saveToPath(*this, path, configuration, registry, validation, false);
}

ConfigurationStorageResult ConfigurationStorage::loadConfiguration(
    ApplicationConfig& configuration,
    const ViewRegistry& registry,
    ValidationResult& validation,
    bool* migrated, uint16_t* sourceVersion)
{
    return loadConfigurationWithRecovery(
        *this,
        PrimaryConfigurationPath,
        BackupConfigurationPath,
        configuration,
        registry,
        validation, migrated, sourceVersion
    );
}

ConfigurationStorageResult ConfigurationStorage::saveConfiguration(
    const ApplicationConfig& configuration,
    const ViewRegistry& registry,
    ValidationResult& validation, const FlashWriteGuard* protection)
{
    const auto startedUs = static_cast<uint64_t>(esp_timer_get_time());
    portENTER_CRITICAL(&_saveStatisticsLock);
    if (_saveAttempts != UINT64_MAX)
        ++_saveAttempts;
    portEXIT_CRITICAL(&_saveStatisticsLock);

    const auto result = saveConfigurationTransaction(configuration, registry, validation, protection);
    const auto finishedUs = static_cast<uint64_t>(esp_timer_get_time());
    const auto durationUs = finishedUs - startedUs;
    const bool saved = result == ConfigurationStorageResult::Success;

    portENTER_CRITICAL(&_saveStatisticsLock);
    auto& completed = saved ? _successfulSaves : _failedSaves;
    if (completed != UINT64_MAX)
        ++completed;
    _totalSaveDurationUs += std::min(durationUs, UINT64_MAX - _totalSaveDurationUs);
    _lastSaveDurationUs = durationUs;
    _maxSaveDurationUs = std::max(_maxSaveDurationUs, durationUs);
    if (saved)
        _lastSuccessfulSaveUs = finishedUs;
    portEXIT_CRITICAL(&_saveStatisticsLock);
    return result;
}

ConfigurationStorage::SaveStatistics ConfigurationStorage::saveStatistics() const
{
    SaveStatistics snapshot;
    portENTER_CRITICAL(&_saveStatisticsLock);
    snapshot.saveAttempts = _saveAttempts;
    snapshot.successfulSaves = _successfulSaves;
    snapshot.failedSaves = _failedSaves;
    const auto totalUs = _totalSaveDurationUs;
    const auto lastUs = _lastSaveDurationUs;
    const auto maxUs = _maxSaveDurationUs;
    const auto lastSuccessfulUs = _lastSuccessfulSaveUs;
    portEXIT_CRITICAL(&_saveStatisticsLock);

    const auto completed = snapshot.successfulSaves +
        std::min(snapshot.failedSaves, UINT64_MAX - snapshot.successfulSaves);
    snapshot.lastSaveDurationMs = lastUs / 1000;
    snapshot.maxSaveDurationMs = maxUs / 1000;
    if (completed)
        snapshot.averageSaveDurationMs = totalUs / completed / 1000;
    if (snapshot.successfulSaves)
        snapshot.lastSuccessfulSaveAgeMs =
            (static_cast<uint64_t>(esp_timer_get_time()) - lastSuccessfulUs) / 1000;
    return snapshot;
}

ConfigurationStorageResult ConfigurationStorage::saveConfigurationTransaction(
    const ApplicationConfig& configuration, const ViewRegistry& registry,
    ValidationResult& validation, const FlashWriteGuard* protection)
{
    if (!_available)
        return ConfigurationStorageResult::StorageUnavailable;

    FlashWriteGuard guard;
    if (!protectWrite(guard, protection))
        return ConfigurationStorageResult::FileWriteFailed;

#if MATRIX_FLASH_PROTECTION_TRACE
    FileTransactionTrace transactionTrace;
#endif
    return saveConfigurationSafely(
        *this,
        PrimaryConfigurationPath,
        BackupConfigurationPath,
        TemporaryConfigurationPath,
        configuration,
        registry,
        validation
    );
}

ConfigurationStorageResult ConfigurationStorage::restoreFactoryConfiguration(
    const ApplicationConfig& configuration, const ViewRegistry& registry,
    ValidationResult& validation, const FlashWriteGuard* protection)
{
    if (!_available)
        return ConfigurationStorageResult::StorageUnavailable;

    FlashWriteGuard guard;
    if (!protectWrite(guard, protection))
        return ConfigurationStorageResult::FileWriteFailed;

#if MATRIX_FLASH_PROTECTION_TRACE
    FileTransactionTrace transactionTrace;
#endif
    const char* primary = PrimaryConfigurationPath;
    const char* backup = BackupConfigurationPath;
    const char* temporary = TemporaryConfigurationPath;

    // The reset marker makes this replacement recoverable even with invalid old files.
    const auto staged = prepareTemporaryConfiguration(*this, temporary, configuration, registry, validation);
    if (staged != ConfigurationStorageResult::Success)
        return staged;

    std::unique_ptr<ApplicationConfig> verified(new (std::nothrow) ApplicationConfig{});
    if (!verified)
    {
        logConfigurationAllocationFailure("verify reset config", sizeof(ApplicationConfig));
        return ConfigurationStorageResult::OutOfMemory;
    }

    if ((LittleFS.exists(backup) && !LittleFS.remove(backup)) ||
        (LittleFS.exists(primary) && !LittleFS.remove(primary)))
        return ConfigurationStorageResult::FileRemoveFailed;

#if MATRIX_FLASH_PROTECTION_TRACE
    FlashProtectionTrace::storage(FlashProtectionTrace::Kind::Rotated);
#endif
    if (!LittleFS.rename(temporary, primary))
        return ConfigurationStorageResult::FileRenameFailed;

#if MATRIX_FLASH_PROTECTION_TRACE
    FlashProtectionTrace::storage(FlashProtectionTrace::Kind::Renamed);
#endif
    const auto readBack = loadFromPath(*this, primary, *verified, registry, validation, true);
    return readBack == ConfigurationStorageResult::Success
        ? compareConfigurations(configuration, *verified)
        : readBack;
}
