#include "ConfigurationStorage.h"

#include "ApplicationConfig.h"
#include "ConfigurationLimits.h"
#include "ConfigurationDefaults.h"
#include "ConfigurationHeapDiagnostics.h"
#include "ConfigurationSerializer.h"
#include "ConfigurationValidator.h"
#include "ValidationResult.h"

#include <Arduino.h>
#include <algorithm>
#include <LittleFS.h>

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
        BoundedPrintBuffer() = default;

        explicit BoundedPrintBuffer(size_t capacity)
        {
            allocate(capacity);
        }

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

        bool hasOverflowed() const
        {
            return _overflowed;
        }

        const uint8_t* data() const
        {
            return _buffer.get();
        }

        size_t size() const
        {
            return _size;
        }

        size_t capacity() const
        {
            return _capacity;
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

        return compareConfigurations(
            configuration,
            *restored
        );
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

        if (!LittleFS.rename(
                temporaryPath,
                primaryPath))
        {
            return ConfigurationStorageResult::FileRenameFailed;
        }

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

bool ConfigurationStorage::begin()
{
    if (_available)
    {
        return true;
    }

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

ConfigurationStorageResult ConfigurationStorage::load(
    const char* path, ApplicationConfig& configuration, const ViewRegistry& registry,
    ValidationResult& validation, bool* migrated, uint16_t* sourceVersion)
{
    return loadFromPath(*this, path, configuration, registry, validation, false,
                        migrated, sourceVersion);
}

ConfigurationStorageResult ConfigurationStorage::save(
    const char* path, const ApplicationConfig& configuration,
    const ViewRegistry& registry, ValidationResult& validation)
{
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
#if DIAGNOSTICS_LEVEL >= 1
        _useTestPaths ? TestPrimaryPath : PrimaryConfigurationPath,
#else
        PrimaryConfigurationPath,
#endif
#if DIAGNOSTICS_LEVEL >= 1
        _useTestPaths ? TestBackupPath : BackupConfigurationPath,
#else
        BackupConfigurationPath,
#endif
        configuration,
        registry,
        validation, migrated, sourceVersion
    );
}

ConfigurationStorageResult ConfigurationStorage::saveConfiguration(
    const ApplicationConfig& configuration,
    const ViewRegistry& registry,
    ValidationResult& validation)
{
    return saveConfigurationSafely(
        *this,
#if DIAGNOSTICS_LEVEL >= 1
        _useTestPaths ? TestPrimaryPath : PrimaryConfigurationPath,
#else
        PrimaryConfigurationPath,
#endif
#if DIAGNOSTICS_LEVEL >= 1
        _useTestPaths ? TestBackupPath : BackupConfigurationPath,
#else
        BackupConfigurationPath,
#endif
#if DIAGNOSTICS_LEVEL >= 1
        _useTestPaths ? TestTemporaryPath : TemporaryConfigurationPath,
#else
        TemporaryConfigurationPath,
#endif
        configuration,
        registry,
        validation
    );
}

ConfigurationStorageResult ConfigurationStorage::restoreFactoryConfiguration(
    const ApplicationConfig& configuration, const ViewRegistry& registry, ValidationResult& validation)
{
    if (!_available)
        return ConfigurationStorageResult::StorageUnavailable;

    const char* primary = PrimaryConfigurationPath;
    const char* backup = BackupConfigurationPath;
    const char* temporary = TemporaryConfigurationPath;
#if DIAGNOSTICS_LEVEL >= 1
    if (_useTestPaths)
    {
        primary = TestPrimaryPath;
        backup = TestBackupPath;
        temporary = TestTemporaryPath;
    }
#endif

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

    if (!LittleFS.rename(temporary, primary))
        return ConfigurationStorageResult::FileRenameFailed;

    const auto readBack = loadFromPath(*this, primary, *verified, registry, validation, true);
    return readBack == ConfigurationStorageResult::Success
        ? compareConfigurations(configuration, *verified)
        : readBack;
}

#if DIAGNOSTICS_LEVEL >= 1

bool ConfigurationStorage::testBoundedPrintBuffer()
{
    unsigned passed = 0;
    unsigned failed = 0;

    const auto check = [&](
        bool condition,
        const char* description)
    {
        if (condition)
        {
            ++passed;
        }
        else
        {
            ++failed;

            Serial.printf(
                "[FAIL] %s\r\n",
                description
            );
        }
    };

    Serial.println();

    constexpr size_t capacity =
        ConfigurationLimits::
            MaxConfigurationFileSize;

    BoundedPrintBuffer buffer(capacity);

    check(
        buffer.isReady(),
        "Bounded buffer allocated"
    );

    if (!buffer.isReady())
    {
        return false;
    }

    check(
        buffer.capacity() == capacity,
        "Bounded buffer capacity correct"
    );

    check(
        buffer.size() == 0,
        "New buffer is empty"
    );

    check(
        !buffer.hasOverflowed(),
        "New buffer has no overflow"
    );

    uint8_t chunk[256];

    memset(chunk, 0x5A, sizeof(chunk));

    size_t remaining = capacity - 1;
    bool writesSucceeded = true;

    while (remaining > 0)
    {
        const size_t count =
            remaining < sizeof(chunk)
                ? remaining
                : sizeof(chunk);

        if (buffer.write(chunk, count) != count)
        {
            writesSucceeded = false;
            break;
        }

        remaining -= count;
    }

    check(
        writesSucceeded &&
        buffer.size() == capacity - 1,
        "Buffer accepts capacity minus one byte"
    );

    check(
        !buffer.hasOverflowed(),
        "No overflow below capacity"
    );

    check(
        buffer.write(static_cast<uint8_t>(0xA5)) == 1,
        "Final available byte accepted"
    );

    check(
        buffer.size() == capacity,
        "Exact buffer capacity accepted"
    );

    check(
        !buffer.hasOverflowed(),
        "Exact capacity does not trigger overflow"
    );

    check(
        buffer.getWriteError() == 0,
        "No write error at exact capacity"
    );

    bool contentCorrect =
        buffer.size() == capacity;

    if (contentCorrect)
    {
        for (size_t i = 0; i < capacity - 1; ++i)
        {
            if (buffer.data()[i] != 0x5A)
            {
                contentCorrect = false;
                break;
            }
        }

        contentCorrect =
            contentCorrect &&
            buffer.data()[capacity - 1] == 0xA5;
    }

    check(
        contentCorrect,
        "Buffer content preserved at exact capacity"
    );

    check(
        buffer.write(static_cast<uint8_t>(0xFF)) == 0,
        "Byte exceeding capacity rejected"
    );

    check(
        buffer.hasOverflowed(),
        "Overflow flag set"
    );

    check(
        buffer.getWriteError() != 0,
        "Write error set after overflow"
    );

    check(
        buffer.size() == capacity,
        "Overflow does not increase buffer size"
    );

    check(
        buffer.write(chunk, sizeof(chunk)) == 0,
        "Subsequent writes rejected after overflow"
    );

    check(
        buffer.size() == capacity &&
        buffer.data()[capacity - 1] == 0xA5,
        "Overflow does not modify final stored byte"
    );

    // --------------------------------------------
    // Verify oversized chunks are not partially
    // accepted when some capacity remains.
    // --------------------------------------------

    BoundedPrintBuffer smallBuffer(4);

    check(
        smallBuffer.isReady(),
        "Small boundary buffer allocated"
    );

    if (smallBuffer.isReady())
    {
        check(
            smallBuffer.write(chunk, 3) == 3,
            "Initial partial-capacity write accepted"
        );

        check(
            smallBuffer.write(chunk, 2) == 0,
            "Oversized chunk rejected completely"
        );

        check(
            smallBuffer.size() == 3,
            "Oversized chunk does not partially write"
        );

        check(
            smallBuffer.hasOverflowed(),
            "Chunk overflow flag set"
        );

        check(
            smallBuffer.write(
                static_cast<uint8_t>(0xFF)
            ) == 0,
            "Remaining capacity inaccessible after overflow"
        );

        check(
            smallBuffer.size() == 3 &&
            smallBuffer.data()[0] == 0x5A &&
            smallBuffer.data()[1] == 0x5A &&
            smallBuffer.data()[2] == 0x5A,
            "Rejected chunk preserves existing content"
        );
    }

    return failed == 0;
}


bool ConfigurationStorage::testTemporaryConfiguration(
    const ViewRegistry& registry)
{
    constexpr char TestPath[] =
        "/config-prepare-test.json";

    unsigned passed = 0;
    unsigned failed = 0;

    const auto check =
        [&](bool condition, const char* description)
    {
        if (condition)
        {
            ++passed;
        }
        else
        {
            ++failed;
        }

        if (!condition)
        {
            Serial.printf("[FAIL] %s\r\n", description);
        }
    };

    Serial.println();

    const bool pathAvailable =
        !LittleFS.exists(TestPath);

    check(
        pathAvailable,
        "Temporary configuration test path available"
    );

    if (!pathAvailable)
    {
        return false;
    }

    struct TestFixture
    {
        ApplicationConfig source;
        ApplicationConfig restored;
        ValidationResult validation;
    };

    std::unique_ptr<TestFixture> fixture(
        new (std::nothrow) TestFixture{}
    );

    check(
        fixture != nullptr,
        "Temporary configuration fixture allocated"
    );

    if (!fixture)
    {
        return false;
    }

    // Prepare a valid configuration.

    ConfigurationDefaults::apply(
        fixture->source,
        ConfigurationProfile::Production
    );

    strcpy(
        fixture->source.device.name,
        "Temporary Configuration Test"
    );

    fixture->source.display.brightness.manualPercent = 100;

    ConfigurationStorageResult result =
        prepareTemporaryConfiguration(
            *this,
            TestPath,
            fixture->source,
            registry,
            fixture->validation
        );

    check(
        result == ConfigurationStorageResult::Success,
        "Temporary configuration prepared successfully"
    );

    check(
        fixture->validation.isValid(),
        "Temporary configuration validation succeeds"
    );

    check(
        LittleFS.exists(TestPath),
        "Prepared temporary configuration exists"
    );

    // Independently reload the prepared file.

    result = load(
        TestPath,
        fixture->restored,
        registry,
        fixture->validation
    );

    check(
        result == ConfigurationStorageResult::Success,
        "Prepared configuration can be reloaded"
    );

    check(
        compareConfigurations(
            fixture->source,
            fixture->restored
        ) == ConfigurationStorageResult::Success,
        "Prepared configuration matches candidate"
    );

    // Detect different configuration values.

    fixture->restored.display.brightness.manualPercent = 41;

    check(
        compareConfigurations(
            fixture->source,
            fixture->restored
        ) == ConfigurationStorageResult::VerificationFailed,
        "Different configuration values detected"
    );

    // Detect different serialized lengths.

    fixture->restored = fixture->source;

    strcpy(
        fixture->restored.device.name,
        "Different"
    );

    check(
        compareConfigurations(
            fixture->source,
            fixture->restored
        ) == ConfigurationStorageResult::VerificationFailed,
        "Different configuration lengths detected"
    );

    // Reject invalid candidate without overwriting
    // the previously prepared file.

    fixture->source.display.brightness.minBrightnessPercent = 90;
    fixture->source.display.brightness.maxBrightnessPercent = 50;

    result = prepareTemporaryConfiguration(
        *this,
        TestPath,
        fixture->source,
        registry,
        fixture->validation
    );

    check(
        result == ConfigurationStorageResult::ValidationFailed,
        "Invalid temporary candidate rejected"
    );

    check(
        !fixture->validation.isValid(),
        "Invalid candidate reports validation errors"
    );

    // Restore the original valid candidate in memory.

    fixture->source.display.brightness.minBrightnessPercent = 1;
    fixture->source.display.brightness.maxBrightnessPercent = 100;

    result = load(
        TestPath,
        fixture->restored,
        registry,
        fixture->validation
    );

    check(
        result == ConfigurationStorageResult::Success,
        "Previous temporary configuration remains readable"
    );

    check(
        compareConfigurations(
            fixture->source,
            fixture->restored
        ) == ConfigurationStorageResult::Success,
        "Rejected candidate preserves previous temporary file"
    );

    // Prepare another valid candidate.

    strcpy(
        fixture->source.device.name,
        "Updated Temporary Configuration"
    );

    fixture->source.display.brightness.manualPercent = 60;

    result = prepareTemporaryConfiguration(
        *this,
        TestPath,
        fixture->source,
        registry,
        fixture->validation
    );

    check(
        result == ConfigurationStorageResult::Success,
        "Existing temporary configuration replaced"
    );

    check(
        fixture->validation.isValid(),
        "Replacement candidate validation succeeds"
    );

    result = load(
        TestPath,
        fixture->restored,
        registry,
        fixture->validation
    );

    check(
        result == ConfigurationStorageResult::Success,
        "Replacement temporary configuration reloaded"
    );

    check(
        compareConfigurations(
            fixture->source,
            fixture->restored
        ) == ConfigurationStorageResult::Success,
        "Replacement temporary configuration matches candidate"
    );

    // Padding with JSON whitespace exercises the actual file limit without
    // requiring a different configuration schema or a large test buffer.
    File boundary = LittleFS.open(TestPath, FILE_APPEND);
    bool padded = boundary && boundary.size() < ConfigurationLimits::MaxConfigurationFileSize;
    if (padded)
    {
        uint8_t spaces[128];
        memset(spaces, ' ', sizeof(spaces));
        size_t remaining = ConfigurationLimits::MaxConfigurationFileSize - boundary.size();
        while (remaining != 0 && padded)
        {
            const size_t count = remaining < sizeof(spaces) ? remaining : sizeof(spaces);
            padded = boundary.write(spaces, count) == count;
            remaining -= count;
        }
        boundary.close();
    }
    check(padded, "Configuration fixture padded to the file limit");
    if (padded)
    {
        check(load(TestPath, fixture->restored, registry, fixture->validation) ==
                  ConfigurationStorageResult::Success &&
              compareConfigurations(fixture->source, fixture->restored) ==
                  ConfigurationStorageResult::Success,
              "File at the size limit loads and verifies exactly");

        boundary = LittleFS.open(TestPath, FILE_APPEND);
        const bool appended = boundary && boundary.write(static_cast<uint8_t>(' ')) == 1;
        boundary.close();
        check(appended && load(TestPath, fixture->restored, registry, fixture->validation) ==
                  ConfigurationStorageResult::FileTooLarge,
              "File one byte over the limit rejected");
    }

    // The streamed parser must still reject content after the root and
    // leave the caller's configuration untouched.
    const auto rewritten = save(TestPath, fixture->source, registry, fixture->validation);
    boundary = LittleFS.open(TestPath, FILE_APPEND);
    const bool trailing = boundary && boundary.write(static_cast<uint8_t>('x')) == 1;
    boundary.close();
    fixture->restored.display.brightness.manualPercent = 41;
    check(rewritten == ConfigurationStorageResult::Success && trailing &&
              load(TestPath, fixture->restored, registry, fixture->validation) ==
                  ConfigurationStorageResult::DeserializationFailed &&
              fixture->restored.display.brightness.manualPercent == 41,
          "Streamed load rejects trailing content without publishing scratch");

    fixture->source.display.sequence.entryCount = ConfigurationLimits::MaxDisplaySequenceEntries + 1;
    BoundedPrintBuffer invalidOutput;
    check(serializeConfiguration(fixture->source, true, invalidOutput) ==
              ConfigurationStorageResult::SerializationFailed && !invalidOutput.isReady(),
          "Invalid serialization bounds fail before reserving output bytes");

    // Cleanup.

    fixture.reset();

    check(
        !LittleFS.exists(TestPath) ||
        LittleFS.remove(TestPath),
        "Temporary configuration test file removed"
    );

    check(
        !LittleFS.exists(TestPath),
        "No residual temporary configuration test file"
    );

    return failed == 0;
}

#if DIAGNOSTICS_LEVEL >= 2

bool ConfigurationStorage::testSafeConfigurationSave(
    const ViewRegistry& registry)
{
    constexpr char PrimaryPath[] =
        "/config-safe-test.json";

    constexpr char BackupPath[] =
        "/config-safe-test.backup.json";

    constexpr char TemporaryPath[] =
        "/config-safe-test.tmp.json";

    unsigned passed = 0;
    unsigned failed = 0;

    const auto check =
        [&](bool condition, const char* description)
    {
        if (condition)
        {
            ++passed;
        }
        else
        {
            ++failed;
        }

        if (!condition)
        {
            Serial.printf("[FAIL] %s\r\n", description);
        }
    };

    Serial.println();
    Serial.println("----------------------------------------");
    Serial.println("Safe Configuration Save Tests");
    Serial.println("----------------------------------------");

    const bool pathsAvailable =
        !LittleFS.exists(PrimaryPath) &&
        !LittleFS.exists(BackupPath) &&
        !LittleFS.exists(TemporaryPath);

    check(
        pathsAvailable,
        "Safe save test paths available"
    );

    if (!pathsAvailable)
    {
        return false;
    }

    struct TestFixture
    {
        ApplicationConfig candidate;
        ApplicationConfig restored;
        ValidationResult validation;
    };

    std::unique_ptr<TestFixture> fixture(
        new (std::nothrow) TestFixture{}
    );

    check(
        fixture != nullptr,
        "Safe save fixture allocated"
    );

    if (!fixture)
    {
        return false;
    }

    ConfigurationDefaults::apply(
        fixture->candidate,
        ConfigurationProfile::Production
    );

    const auto saveCandidate =
        [&]() -> ConfigurationStorageResult
    {
        return saveConfigurationSafely(
            *this,
            PrimaryPath,
            BackupPath,
            TemporaryPath,
            fixture->candidate,
            registry,
            fixture->validation
        );
    };

    const auto containsConfiguration =
        [&](const char* path, const char* expectedName)
    {
        const ConfigurationStorageResult result =
            load(
                path,
                fixture->restored,
                registry,
                fixture->validation
            );

        return
            result == ConfigurationStorageResult::Success &&
            fixture->validation.isValid() &&
            strcmp(
                fixture->restored.device.name,
                expectedName
            ) == 0;
    };

    // ----------------------------------------
    // First save: no existing committed files.
    // ----------------------------------------

    strcpy(
        fixture->candidate.device.name,
        "Configuration A"
    );

    check(
        saveCandidate() == ConfigurationStorageResult::Success,
        "First configuration save succeeds"
    );

    check(
        containsConfiguration(PrimaryPath, "Configuration A"),
        "First primary contains configuration A"
    );

    check(
        !LittleFS.exists(BackupPath),
        "First save does not create unnecessary backup"
    );

    check(
        !LittleFS.exists(TemporaryPath),
        "First save consumes temporary file"
    );

    // ----------------------------------------
    // Second save: rotate primary to backup.
    // ----------------------------------------

    strcpy(
        fixture->candidate.device.name,
        "Configuration B"
    );

    check(
        saveCandidate() == ConfigurationStorageResult::Success,
        "Second configuration save succeeds"
    );

    check(
        containsConfiguration(PrimaryPath, "Configuration B"),
        "Second primary contains configuration B"
    );

    check(
        containsConfiguration(BackupPath, "Configuration A"),
        "Backup contains previous configuration A"
    );

    check(
        !LittleFS.exists(TemporaryPath),
        "Second save consumes temporary file"
    );

    // ----------------------------------------
    // Third save: replace previous backup.
    // ----------------------------------------

    strcpy(
        fixture->candidate.device.name,
        "Configuration C"
    );

    check(
        saveCandidate() == ConfigurationStorageResult::Success,
        "Third configuration save succeeds"
    );

    check(
        containsConfiguration(PrimaryPath, "Configuration C"),
        "Third primary contains configuration C"
    );

    check(
        containsConfiguration(BackupPath, "Configuration B"),
        "Backup rotated to configuration B"
    );

    check(
        !LittleFS.exists(TemporaryPath),
        "Third save consumes temporary file"
    );

    // ----------------------------------------
    // Invalid candidate must preserve both
    // committed configurations.
    // ----------------------------------------

    fixture->candidate.display.brightness.minBrightnessPercent = 90;
    fixture->candidate.display.brightness.maxBrightnessPercent = 50;

    check(
        saveCandidate() ==
            ConfigurationStorageResult::ValidationFailed,
        "Invalid candidate rejected"
    );

    check(
        !fixture->validation.isValid(),
        "Invalid candidate reports validation errors"
    );

    check(
        containsConfiguration(PrimaryPath, "Configuration C"),
        "Rejected candidate preserves primary"
    );

    check(
        containsConfiguration(BackupPath, "Configuration B"),
        "Rejected candidate preserves backup"
    );

    check(
        !LittleFS.exists(TemporaryPath),
        "Rejected candidate does not create temporary file"
    );

    fixture->candidate.display.brightness.minBrightnessPercent = 1;
    fixture->candidate.display.brightness.maxBrightnessPercent = 100;

    // ----------------------------------------
    // Missing primary with valid backup.
    // ----------------------------------------

    check(
        LittleFS.remove(PrimaryPath),
        "Primary removed to simulate interrupted save"
    );

    strcpy(
        fixture->candidate.device.name,
        "Configuration D"
    );

    check(
        saveCandidate() == ConfigurationStorageResult::Success,
        "Save succeeds with missing primary"
    );

    check(
        containsConfiguration(PrimaryPath, "Configuration D"),
        "Missing primary replaced by configuration D"
    );

    check(
        containsConfiguration(BackupPath, "Configuration B"),
        "Existing valid backup preserved"
    );

    check(
        !LittleFS.exists(TemporaryPath),
        "Recovery save consumes temporary file"
    );

    // ----------------------------------------
    // Corrupted primary with valid backup.
    // ----------------------------------------

    {
        File file =
            LittleFS.open(PrimaryPath, FILE_WRITE);

        bool written = false;

        if (file)
        {
            constexpr char InvalidJson[] = "{invalid";

            written =
                file.write(
                    reinterpret_cast<const uint8_t*>(InvalidJson),
                    sizeof(InvalidJson) - 1
                ) == sizeof(InvalidJson) - 1;

            file.flush();
            file.close();
        }

        check(
            written,
            "Corrupted primary prepared"
        );
    }

    strcpy(
        fixture->candidate.device.name,
        "Configuration E"
    );

    check(
        saveCandidate() == ConfigurationStorageResult::Success,
        "Save succeeds with corrupted primary"
    );

    check(
        containsConfiguration(PrimaryPath, "Configuration E"),
        "Corrupted primary replaced by configuration E"
    );

    check(
        containsConfiguration(BackupPath, "Configuration B"),
        "Corrupted primary does not replace valid backup"
    );

    check(
        !LittleFS.exists(TemporaryPath),
        "Corrupted-primary save consumes temporary file"
    );

    // ----------------------------------------
    // Abandoned temporary file.
    // ----------------------------------------

    strcpy(
        fixture->candidate.device.name,
        "Abandoned Configuration"
    );

    check(
        save(
            TemporaryPath,
            fixture->candidate,
            registry,
            fixture->validation
        ) == ConfigurationStorageResult::Success,
        "Abandoned temporary configuration prepared"
    );

    strcpy(
        fixture->candidate.device.name,
        "Configuration F"
    );

    check(
        saveCandidate() == ConfigurationStorageResult::Success,
        "Save replaces abandoned temporary configuration"
    );

    check(
        containsConfiguration(PrimaryPath, "Configuration F"),
        "New candidate committed instead of abandoned candidate"
    );

    check(
        containsConfiguration(BackupPath, "Configuration E"),
        "Previous valid primary rotated to backup"
    );

    check(
        !LittleFS.exists(TemporaryPath),
        "Abandoned temporary file consumed"
    );

    // ----------------------------------------
    // Cleanup.
    // ----------------------------------------

    fixture.reset();

    check(
        !LittleFS.exists(PrimaryPath) ||
        LittleFS.remove(PrimaryPath),
        "Safe save test primary removed"
    );

    check(
        !LittleFS.exists(BackupPath) ||
        LittleFS.remove(BackupPath),
        "Safe save test backup removed"
    );

    check(
        !LittleFS.exists(TemporaryPath) ||
        LittleFS.remove(TemporaryPath),
        "Safe save test temporary removed"
    );

    check(
        !LittleFS.exists(PrimaryPath) &&
        !LittleFS.exists(BackupPath) &&
        !LittleFS.exists(TemporaryPath),
        "No residual safe save test files"
    );

    Serial.printf(
        "[SAFE SAVE TEST] %u passed, %u failed\r\n",
        passed,
        failed
    );

    return failed == 0;
}

bool ConfigurationStorage::testConfigurationRecovery(
    const ViewRegistry& registry)
{
    constexpr char PrimaryPath[] =
        "/config-recovery-test.json";

    constexpr char BackupPath[] =
        "/config-recovery-test.backup.json";

    constexpr char TemporaryPath[] =
        "/config-recovery-test.tmp.json";

    unsigned passed = 0;
    unsigned failed = 0;

    const auto check =
        [&](bool condition, const char* description)
    {
        if (condition)
        {
            ++passed;
        }
        else
        {
            ++failed;
        }

        if (!condition)
        {
            Serial.printf("[FAIL] %s\r\n", description);
        }
    };

    Serial.println();
    Serial.println("----------------------------------------");
    Serial.println("Configuration Recovery Tests");
    Serial.println("----------------------------------------");

    const bool pathsAvailable =
        !LittleFS.exists(PrimaryPath) &&
        !LittleFS.exists(BackupPath) &&
        !LittleFS.exists(TemporaryPath);

    check(
        pathsAvailable,
        "Recovery test paths available"
    );

    if (!pathsAvailable)
    {
        return false;
    }

    struct TestFixture
    {
        ApplicationConfig source;
        ApplicationConfig destination;
        ValidationResult validation;
    };

    std::unique_ptr<TestFixture> fixture(
        new (std::nothrow) TestFixture{}
    );

    check(
        fixture != nullptr,
        "Recovery test fixture allocated"
    );

    if (!fixture)
    {
        return false;
    }

    ConfigurationDefaults::apply(
        fixture->source,
        ConfigurationProfile::Production
    );

    const auto writeConfiguration =
        [&](const char* path, const char* name)
    {
        strcpy(fixture->source.device.name, name);

        return save(
            path,
            fixture->source,
            registry,
            fixture->validation
        ) == ConfigurationStorageResult::Success;
    };

    const auto writeInvalidConfiguration =
        [&](const char* path)
    {
        File file = LittleFS.open(path, FILE_WRITE);

        if (!file)
        {
            return false;
        }

        constexpr char InvalidJson[] = "{invalid";

        const size_t written =
            file.write(
                reinterpret_cast<const uint8_t*>(InvalidJson),
                sizeof(InvalidJson) - 1
            );

        file.flush();
        file.close();

        return written == sizeof(InvalidJson) - 1;
    };

    const auto removeFile =
        [](const char* path)
    {
        return
            !LittleFS.exists(path) ||
            LittleFS.remove(path);
    };

    const auto recover =
        [&]() -> ConfigurationStorageResult
    {
        ConfigurationDefaults::apply(
            fixture->destination,
            ConfigurationProfile::Production
        );

        strcpy(
            fixture->destination.device.name,
            "Recovery Sentinel"
        );

        fixture->destination.display.brightness.manualPercent = 42;

        return loadConfigurationWithRecovery(
            *this,
            PrimaryPath,
            BackupPath,
            fixture->destination,
            registry,
            fixture->validation
        );
    };

    const auto destinationMatches =
        [&](const char* name)
    {
        return strcmp(
            fixture->destination.device.name,
            name
        ) == 0;
    };

    const auto destinationUnchanged =
        [&]()
    {
        return
            destinationMatches("Recovery Sentinel") &&
            fixture->destination.display.brightness.manualPercent == 42;
    };

    // ----------------------------------------
    // First boot: no configuration files.
    // ----------------------------------------

    check(
        recover() == ConfigurationStorageResult::FileNotFound,
        "Missing committed files report FileNotFound"
    );

    check(
        destinationUnchanged(),
        "First-boot recovery leaves destination unchanged"
    );

    check(
        fixture->validation.isValid(),
        "Missing files do not produce validation errors"
    );

    check(
        !LittleFS.exists(PrimaryPath) &&
        !LittleFS.exists(BackupPath) &&
        !LittleFS.exists(TemporaryPath),
        "First-boot recovery creates no files"
    );

    // ----------------------------------------
    // Only an abandoned temporary file exists.
    // ----------------------------------------

    check(
        writeConfiguration(
            TemporaryPath,
            "Uncommitted Configuration"
        ),
        "Abandoned temporary configuration prepared"
    );

    check(
        recover() == ConfigurationStorageResult::FileNotFound,
        "Temporary configuration ignored during recovery"
    );

    check(
        destinationUnchanged(),
        "Temporary-only recovery leaves destination unchanged"
    );

    check(
        LittleFS.exists(TemporaryPath),
        "Abandoned temporary file remains untouched"
    );

    // ----------------------------------------
    // Valid primary, no backup.
    // ----------------------------------------

    check(
        writeConfiguration(
            PrimaryPath,
            "Primary Configuration"
        ),
        "Valid primary configuration prepared"
    );

    check(
        recover() == ConfigurationStorageResult::Success,
        "Recovery succeeds with primary only"
    );

    check(
        destinationMatches("Primary Configuration"),
        "Primary configuration selected"
    );

    check(
        fixture->validation.isValid(),
        "Primary recovery validation succeeds"
    );

    check(
        !LittleFS.exists(BackupPath),
        "Primary-only recovery creates no backup"
    );

    // ----------------------------------------
    // Both committed configurations are valid.
    // ----------------------------------------

    check(
        writeConfiguration(
            BackupPath,
            "Backup Configuration"
        ),
        "Valid backup configuration prepared"
    );

    check(
        recover() == ConfigurationStorageResult::Success,
        "Recovery succeeds with both committed files"
    );

    check(
        destinationMatches("Primary Configuration"),
        "Primary preferred over valid backup"
    );

    // ----------------------------------------
    // Missing primary, valid backup.
    // ----------------------------------------

    check(
        removeFile(PrimaryPath),
        "Primary removed to simulate interrupted commit"
    );

    check(
        recover() == ConfigurationStorageResult::Success,
        "Recovery succeeds with missing primary"
    );

    check(
        destinationMatches("Backup Configuration"),
        "Backup selected when primary is missing"
    );

    check(
        fixture->validation.isValid(),
        "Backup recovery validation succeeds"
    );

    check(
        !LittleFS.exists(PrimaryPath),
        "Recovery does not automatically recreate primary"
    );

    check(
        LittleFS.exists(BackupPath),
        "Valid backup remains available"
    );

    // ----------------------------------------
    // Corrupted primary, valid backup.
    // ----------------------------------------

    check(
        writeInvalidConfiguration(PrimaryPath),
        "Corrupted primary configuration prepared"
    );

    check(
        recover() == ConfigurationStorageResult::Success,
        "Recovery succeeds with corrupted primary"
    );

    check(
        destinationMatches("Backup Configuration"),
        "Backup selected when primary is corrupted"
    );

    check(
        fixture->validation.isValid(),
        "Successful backup load clears primary errors"
    );

    check(
        load(
            PrimaryPath,
            fixture->source,
            registry,
            fixture->validation
        ) == ConfigurationStorageResult::DeserializationFailed,
        "Corrupted primary remains untouched"
    );

    // ----------------------------------------
    // Corrupted primary, missing backup.
    // ----------------------------------------

    check(
        removeFile(BackupPath),
        "Backup removed for unrecoverable primary test"
    );

    check(
        recover() == ConfigurationStorageResult::RecoveryRequired,
        "Corrupted primary without backup requires recovery"
    );

    check(
        destinationUnchanged(),
        "Failed primary recovery leaves destination unchanged"
    );

    check(
        !fixture->validation.isValid(),
        "Primary validation errors preserved"
    );

    check(
        LittleFS.exists(PrimaryPath) &&
        !LittleFS.exists(BackupPath),
        "Failed recovery preserves existing file state"
    );

    // ----------------------------------------
    // Both committed configurations corrupted.
    // ----------------------------------------

    check(
        writeInvalidConfiguration(BackupPath),
        "Corrupted backup configuration prepared"
    );

    check(
        recover() == ConfigurationStorageResult::RecoveryRequired,
        "Two corrupted committed files require recovery"
    );

    check(
        destinationUnchanged(),
        "Two corrupted files leave destination unchanged"
    );

    check(
        !fixture->validation.isValid(),
        "Unrecoverable configuration reports validation errors"
    );

    check(
        LittleFS.exists(PrimaryPath) &&
        LittleFS.exists(BackupPath),
        "Both corrupted committed files preserved"
    );

    // ----------------------------------------
    // Missing primary, corrupted backup.
    // ----------------------------------------

    check(
        removeFile(PrimaryPath),
        "Primary removed for invalid backup test"
    );

    check(
        recover() == ConfigurationStorageResult::RecoveryRequired,
        "Corrupted backup without primary requires recovery"
    );

    check(
        destinationUnchanged(),
        "Invalid backup leaves destination unchanged"
    );

    check(
        !fixture->validation.isValid(),
        "Invalid backup validation errors reported"
    );

    // ----------------------------------------
    // Valid primary, corrupted backup.
    // ----------------------------------------

    check(
        writeConfiguration(
            PrimaryPath,
            "Restored Primary"
        ),
        "Valid primary restored"
    );

    check(
        recover() == ConfigurationStorageResult::Success,
        "Valid primary accepted despite corrupted backup"
    );

    check(
        destinationMatches("Restored Primary"),
        "Valid primary selected despite corrupted backup"
    );

    check(
        fixture->validation.isValid(),
        "Successful recovery clears previous validation errors"
    );

    // ----------------------------------------
    // Unavailable storage.
    // ----------------------------------------

    ConfigurationStorage unavailableStorage;

    strcpy(
        fixture->destination.device.name,
        "Recovery Sentinel"
    );

    fixture->destination.display.brightness.manualPercent = 42;

    check(
        loadConfigurationWithRecovery(
            unavailableStorage,
            PrimaryPath,
            BackupPath,
            fixture->destination,
            registry,
            fixture->validation
        ) == ConfigurationStorageResult::StorageUnavailable,
        "Unavailable storage rejects recovery"
    );

    check(
        destinationUnchanged(),
        "Unavailable storage leaves destination unchanged"
    );

    // ----------------------------------------
    // Verify temporary file was never modified.
    // ----------------------------------------

    check(
        load(
            TemporaryPath,
            fixture->destination,
            registry,
            fixture->validation
        ) == ConfigurationStorageResult::Success,
        "Abandoned temporary file remains readable"
    );

    check(
        destinationMatches("Uncommitted Configuration"),
        "Abandoned temporary configuration remains unchanged"
    );

    // ----------------------------------------
    // Cleanup.
    // ----------------------------------------

    fixture.reset();

    check(
        removeFile(PrimaryPath),
        "Recovery test primary removed"
    );

    check(
        removeFile(BackupPath),
        "Recovery test backup removed"
    );

    check(
        removeFile(TemporaryPath),
        "Recovery test temporary removed"
    );

    check(
        !LittleFS.exists(PrimaryPath) &&
        !LittleFS.exists(BackupPath) &&
        !LittleFS.exists(TemporaryPath),
        "No residual recovery test files"
    );

    Serial.printf(
        "[RECOVERY TEST] %u passed, %u failed\r\n",
        passed,
        failed
    );

    return failed == 0;
}

bool ConfigurationStorage::testUnsupportedSchemaProtection(
    const ViewRegistry& registry)
{
    constexpr char PrimaryPath[] =
        "/config-schema-test.json";

    constexpr char BackupPath[] =
        "/config-schema-test.backup.json";

    constexpr char TemporaryPath[] =
        "/config-schema-test.tmp.json";

    unsigned passed = 0;
    unsigned failed = 0;

    const auto check =
        [&](bool condition, const char* description)
    {
        if (condition)
        {
            ++passed;
        }
        else
        {
            ++failed;
        }

        if (!condition)
        {
            Serial.printf("[FAIL] %s\r\n", description);
        }
    };

    Serial.println();
    Serial.println("----------------------------------------");
    Serial.println("Unsupported Schema Protection Tests");
    Serial.println("----------------------------------------");

    const bool pathsAvailable =
        !LittleFS.exists(PrimaryPath) &&
        !LittleFS.exists(BackupPath) &&
        !LittleFS.exists(TemporaryPath);

    check(
        pathsAvailable,
        "Schema protection test paths available"
    );

    if (!pathsAvailable)
    {
        return false;
    }

    struct TestFixture
    {
        ApplicationConfig source;
        ApplicationConfig destination;
        ValidationResult validation;
    };

    std::unique_ptr<TestFixture> fixture(
        new (std::nothrow) TestFixture{}
    );

    check(
        fixture != nullptr,
        "Schema protection fixture allocated"
    );

    if (!fixture)
    {
        return false;
    }

    // ----------------------------------------
    // Local diagnostic helpers.
    // ----------------------------------------

    const auto removeFile =
        [](const char* path)
    {
        return
            !LittleFS.exists(path) ||
            LittleFS.remove(path);
    };

    const auto writeRawFile =
        [](const char* path, const char* content)
    {
        File file = LittleFS.open(path, FILE_WRITE);

        if (!file)
        {
            return false;
        }

        const size_t length = strlen(content);

        const size_t written =
            file.write(
                reinterpret_cast<const uint8_t*>(content),
                length
            );

        file.flush();

        const bool writeError =
            file.getWriteError() != 0;

        file.close();

        return written == length && !writeError;
    };

    const auto readRawFile =
        [](const char* path, String& content)
    {
        content = "";

        File file = LittleFS.open(path, FILE_READ);

        if (!file)
        {
            return false;
        }

        const size_t size = file.size();

        if (file.isDirectory() ||
            size > ConfigurationLimits::MaxConfigurationFileSize + 1)
        {
            file.close();

            return false;
        }

        if (!content.reserve(size))
        {
            file.close();

            return false;
        }

        uint8_t buffer[256];

        size_t remaining = size;

        while (remaining > 0)
        {
            const size_t requested =
                remaining < sizeof(buffer)
                    ? remaining
                    : sizeof(buffer);

            const size_t received =
                file.read(buffer, requested);

            if (received == 0 ||
                received > requested)
            {
                file.close();

                return false;
            }

            if (!content.concat(
                    reinterpret_cast<const char*>(buffer),
                    received))
            {
                file.close();

                return false;
            }

            remaining -= received;
        }

        file.close();

        return content.length() == size;
    };

    const auto writeValidConfiguration =
        [&](const char* path, const char* name)
    {
        ConfigurationDefaults::apply(
            fixture->source,
            ConfigurationProfile::Production
        );

        strcpy(fixture->source.device.name, name);

        return save(
            path,
            fixture->source,
            registry,
            fixture->validation
        ) == ConfigurationStorageResult::Success;
    };

    const auto writeUnsupportedConfiguration =
        [&](const char* path, uint64_t schemaVersion)
    {
        char json[256];

        const int length = snprintf(
            json,
            sizeof(json),
            "{\n"
            "  \"schemaVersion\": %llu,\n"
            "  \"futureSection\": {\n"
            "    \"value\": \"Preserve this configuration\"\n"
            "  }\n"
            "}\n",
            static_cast<unsigned long long>(
                schemaVersion
            )
        );

        if (length <= 0 ||
            static_cast<size_t>(length) >= sizeof(json))
        {
            return false;
        }

        return writeRawFile(path, json);
    };

    // ----------------------------------------
    // Supported diagnostic file states.
    // ----------------------------------------

    enum class FileState : uint8_t
    {
        Missing,
        Valid,
        Corrupted,
        NewerSchema,
        OlderSchema,
        OverflowSchema,
        ExcessiveNesting,
        Oversized
    };

    constexpr uint16_t NewerSchemaVersion =
        ConfigurationLimits::SchemaVersion + 1;

    constexpr uint16_t OlderSchemaVersion = 0;


    const auto writeOversizedConfiguration =
        [&](const char* path)
    {
        File file = LittleFS.open(
            path,
            FILE_WRITE
        );

        if (!file)
        {
            return false;
        }

        constexpr char Json[] =
            "{\"schemaVersion\":2}";

        const size_t jsonLength =
            sizeof(Json) - 1;

        bool success =
            file.write(
                reinterpret_cast<const uint8_t*>(Json),
                jsonLength
            ) == jsonLength;

        uint8_t padding[256];

        memset(
            padding,
            ' ',
            sizeof(padding)
        );

        const size_t targetSize =
            ConfigurationLimits::MaxConfigurationFileSize + 1;

        size_t remaining =
            targetSize - jsonLength;

        while (success && remaining > 0)
        {
            const size_t chunkSize =
                remaining < sizeof(padding)
                    ? remaining
                    : sizeof(padding);

            if (file.write(
                    padding,
                    chunkSize) != chunkSize)
            {
                success = false;
                break;
            }

            remaining -= chunkSize;
        }

        file.flush();

        success =
            success &&
            remaining == 0 &&
            file.getWriteError() == 0;

        file.close();

        return success;
    };

    const auto prepareFile =
        [&](const char* path,
            FileState state,
            const char* name)
    {
        switch (state)
        {
            case FileState::Missing:

                return removeFile(path);

            case FileState::Valid:

                return writeValidConfiguration(
                    path,
                    name
                );

            case FileState::Corrupted:

                return writeRawFile(
                    path,
                    "{invalid"
                );

            case FileState::NewerSchema:

                return writeUnsupportedConfiguration(
                    path,
                    NewerSchemaVersion
                );

            case FileState::OlderSchema:

                return writeUnsupportedConfiguration(
                    path,
                    OlderSchemaVersion
                );

            case FileState::OverflowSchema:

                return writeUnsupportedConfiguration(
                    path,
                    65536ULL
                );

            case FileState::ExcessiveNesting:

                return writeRawFile(
                    path,
                    "{\"schemaVersion\":2,"
                    "\"futureSection\":"
                    "[[[[[[[[[[[[0]]]]]]]]]]]]}"
                );

            case FileState::Oversized:

                return writeOversizedConfiguration(path);
        }

        return false;
    };

    // ----------------------------------------
    // Exact file content snapshots.
    // ----------------------------------------

    struct FileSnapshot
    {
        bool exists = false;
        String content;
    };

    const auto captureFile =
        [&](const char* path, FileSnapshot& snapshot)
    {
        snapshot.exists = LittleFS.exists(path);
        snapshot.content = "";

        if (!snapshot.exists)
        {
            return true;
        }

        return readRawFile(
            path,
            snapshot.content
        );
    };

    const auto fileUnchanged =
        [&](const char* path,
            const FileSnapshot& snapshot)
    {
        const bool exists = LittleFS.exists(path);

        if (exists != snapshot.exists)
        {
            return false;
        }

        if (!exists)
        {
            return true;
        }

        String currentContent;

        return
            readRawFile(path, currentContent) &&
            currentContent == snapshot.content;
    };

    // ----------------------------------------
    // Schema protection scenarios.
    // ----------------------------------------

    struct TestScenario
    {
        const char* description;
        FileState primary;
        FileState backup;
        const char* expectedConfiguration;
    };

    const TestScenario scenarios[] =
    {
        {
            "Newer primary, valid backup",
            FileState::NewerSchema,
            FileState::Valid,
            "Backup Configuration"
        },
        {
            "Valid primary, newer backup",
            FileState::Valid,
            FileState::NewerSchema,
            "Primary Configuration"
        },
        {
            "Newer primary, missing backup",
            FileState::NewerSchema,
            FileState::Missing,
            nullptr
        },
        {
            "Missing primary, newer backup",
            FileState::Missing,
            FileState::NewerSchema,
            nullptr
        },
        {
            "Both configurations use newer schema",
            FileState::NewerSchema,
            FileState::NewerSchema,
            nullptr
        },
        {
            "Newer primary, corrupted backup",
            FileState::NewerSchema,
            FileState::Corrupted,
            nullptr
        },
        {
            "Corrupted primary, newer backup",
            FileState::Corrupted,
            FileState::NewerSchema,
            nullptr
        },
        {
            "Older primary, valid backup",
            FileState::OlderSchema,
            FileState::Valid,
            "Backup Configuration"
        },
        {
            "Valid primary, older backup",
            FileState::Valid,
            FileState::OlderSchema,
            "Primary Configuration"
        },
        {
            "Older primary, newer backup",
            FileState::OlderSchema,
            FileState::NewerSchema,
            nullptr
        },
        {
            "Overflow schema primary, valid backup",
            FileState::OverflowSchema,
            FileState::Valid,
            "Backup Configuration"
        },
        {
            "Valid primary, overflow schema backup",
            FileState::Valid,
            FileState::OverflowSchema,
            "Primary Configuration"
        },
        {
            "Excessive nesting primary, valid backup",
            FileState::ExcessiveNesting,
            FileState::Valid,
            "Backup Configuration"
        },
        {
            "Valid primary, excessive nesting backup",
            FileState::Valid,
            FileState::ExcessiveNesting,
            "Primary Configuration"
        },
        {
            "Oversized primary, valid backup",
            FileState::Oversized,
            FileState::Valid,
            "Backup Configuration"
        },
        {
            "Valid primary, oversized backup",
            FileState::Valid,
            FileState::Oversized,
            "Primary Configuration"
        }        
    };

    for (const TestScenario& scenario : scenarios)
    {
        Serial.println();

        Serial.printf(
            "[SCHEMA TEST] %s\r\n",
            scenario.description
        );

        const bool prepared =
            prepareFile(
                PrimaryPath,
                scenario.primary,
                "Primary Configuration"
            ) &&
            prepareFile(
                BackupPath,
                scenario.backup,
                "Backup Configuration"
            ) &&
            removeFile(TemporaryPath);

        check(
            prepared,
            "Schema protection scenario prepared"
        );

        if (!prepared)
        {
            continue;
        }

        FileSnapshot primarySnapshot;
        FileSnapshot backupSnapshot;
        FileSnapshot temporarySnapshot;

        const bool snapshotsCaptured =
            captureFile(
                PrimaryPath,
                primarySnapshot
            ) &&
            captureFile(
                BackupPath,
                backupSnapshot
            ) &&
            captureFile(
                TemporaryPath,
                temporarySnapshot
            );

        check(
            snapshotsCaptured,
            "Committed file snapshots captured"
        );

        if (!snapshotsCaptured)
        {
            continue;
        }

        // Prepare a sentinel destination.

        ConfigurationDefaults::apply(
            fixture->destination,
            ConfigurationProfile::Production
        );

        strcpy(
            fixture->destination.device.name,
            "Schema Recovery Sentinel"
        );

        fixture->destination.display.brightness.manualPercent = 42;

        const ConfigurationStorageResult loadResult =
            loadConfigurationWithRecovery(
                *this,
                PrimaryPath,
                BackupPath,
                fixture->destination,
                registry,
                fixture->validation
            );

        const bool recoveryExpected =
            scenario.expectedConfiguration != nullptr;

        check(
            loadResult ==
                (recoveryExpected
                    ? ConfigurationStorageResult::Success
                    : ConfigurationStorageResult::RecoveryRequired),
            "Recovery returns expected result"
        );

        if (recoveryExpected)
        {
            check(
                strcmp(
                    fixture->destination.device.name,
                    scenario.expectedConfiguration
                ) == 0,
                "Correct supported configuration selected"
            );

            check(
                fixture->validation.isValid(),
                "Successful recovery clears validation errors"
            );
        }
        else
        {
            check(
                strcmp(
                    fixture->destination.device.name,
                    "Schema Recovery Sentinel"
                ) == 0 &&
                fixture->destination.display.brightness.manualPercent == 42,
                "Failed recovery preserves destination"
            );

            check(
                !fixture->validation.isValid(),
                "Failed recovery reports validation errors"
            );
        }

        check(
            fileUnchanged(
                PrimaryPath,
                primarySnapshot
            ),
            "Recovery preserves primary file"
        );

        check(
            fileUnchanged(
                BackupPath,
                backupSnapshot
            ),
            "Recovery preserves backup file"
        );

        // Attempt to save a supported configuration.

        ConfigurationDefaults::apply(
            fixture->source,
            ConfigurationProfile::Production
        );

        strcpy(
            fixture->source.device.name,
            "Replacement Configuration"
        );

        const ConfigurationStorageResult saveResult =
            saveConfigurationSafely(
                *this,
                PrimaryPath,
                BackupPath,
                TemporaryPath,
                fixture->source,
                registry,
                fixture->validation
            );

        check(
            saveResult ==
                ConfigurationStorageResult::RecoveryRequired,
            "Protected committed configuration blocks saving"
        );

        const bool oversizedScenario =
            scenario.primary == FileState::Oversized ||
            scenario.backup == FileState::Oversized;

        const bool nestingScenario =
            scenario.primary == FileState::ExcessiveNesting ||
            scenario.backup == FileState::ExcessiveNesting;

        bool expectedProtectionError = false;

        if (oversizedScenario)
        {
            // File size rejection occurs before parsing.
            // No JSON validation errors are expected.

            expectedProtectionError =
                fixture->validation.isValid();
        }
        else if (nestingScenario)
        {
            for (size_t i = 0;
                i < fixture->validation.errorCount();
                ++i)
            {
                const ValidationError* error =
                    fixture->validation.getError(i);

                if (error != nullptr &&
                    error->code ==
                        ValidationErrorCode::JsonNestingLimitExceeded)
                {
                    expectedProtectionError = true;
                    break;
                }
            }
        }
        else
        {
            expectedProtectionError =
                containsUnsupportedSchemaError(
                    fixture->validation
                );
        }

        check(
            expectedProtectionError,
            "Expected protection error classification"
        );
        check(
            fileUnchanged(
                PrimaryPath,
                primarySnapshot
            ),
            "Rejected save preserves exact primary content"
        );

        check(
            fileUnchanged(
                BackupPath,
                backupSnapshot
            ),
            "Rejected save preserves exact backup content"
        );

        check(
            fileUnchanged(
                TemporaryPath,
                temporarySnapshot
            ),
            "Rejected save does not create temporary file"
        );
    }

    // ----------------------------------------
    // Unsupported temporary configuration.
    //
    // Unlike primary and backup, this file
    // has never been committed.
    // ----------------------------------------

    Serial.println();

    Serial.println(
        "[SCHEMA TEST] Unsupported temporary configuration"
    );

    const bool temporaryScenarioPrepared =
        writeValidConfiguration(
            PrimaryPath,
            "Current Configuration"
        ) &&
        removeFile(BackupPath) &&
        writeUnsupportedConfiguration(
            TemporaryPath,
            NewerSchemaVersion
        );

    check(
        temporaryScenarioPrepared,
        "Unsupported temporary scenario prepared"
    );

    if (temporaryScenarioPrepared)
    {
        ConfigurationDefaults::apply(
            fixture->source,
            ConfigurationProfile::Production
        );

        strcpy(
            fixture->source.device.name,
            "New Configuration"
        );

        const ConfigurationStorageResult saveResult =
            saveConfigurationSafely(
                *this,
                PrimaryPath,
                BackupPath,
                TemporaryPath,
                fixture->source,
                registry,
                fixture->validation
            );

        check(
            saveResult ==
                ConfigurationStorageResult::Success,
            "Unsupported temporary file does not block saving"
        );

        check(
            fixture->validation.isValid(),
            "Successful save has no validation errors"
        );

        check(
            load(
                PrimaryPath,
                fixture->destination,
                registry,
                fixture->validation
            ) == ConfigurationStorageResult::Success &&
            strcmp(
                fixture->destination.device.name,
                "New Configuration"
            ) == 0,
            "Supported replacement committed"
        );

        check(
            load(
                BackupPath,
                fixture->destination,
                registry,
                fixture->validation
            ) == ConfigurationStorageResult::Success &&
            strcmp(
                fixture->destination.device.name,
                "Current Configuration"
            ) == 0,
            "Previous committed configuration preserved"
        );

        check(
            !LittleFS.exists(TemporaryPath),
            "Unsupported temporary file replaced and consumed"
        );
    }

    // ----------------------------------------
    // Cleanup.
    // ----------------------------------------

    fixture.reset();

    check(
        removeFile(PrimaryPath),
        "Schema protection test primary removed"
    );

    check(
        removeFile(BackupPath),
        "Schema protection test backup removed"
    );

    check(
        removeFile(TemporaryPath),
        "Schema protection test temporary removed"
    );

    check(
        !LittleFS.exists(PrimaryPath) &&
        !LittleFS.exists(BackupPath) &&
        !LittleFS.exists(TemporaryPath),
        "No residual schema protection test files"
    );

    Serial.printf(
        "[SCHEMA TEST] %u passed, %u failed\r\n",
        passed,
        failed
    );

    return failed == 0;
}


bool ConfigurationStorage::testConfigurationFailureScenarios(
    const ViewRegistry& registry)
{
    using Result = ConfigurationStorageResult;

    constexpr char PrimaryPath[] =
        "/config-failure-test.json";

    constexpr char BackupPath[] =
        "/config-failure-test.backup.json";

    constexpr char TemporaryPath[] =
        "/config-failure-test.tmp.json";

    unsigned passed = 0;
    unsigned failed = 0;

    const auto check =
        [&](bool condition, const char* description)
    {
        if (condition)
        {
            ++passed;
        }
        else
        {
            ++failed;

            Serial.printf(
                "[FAIL] %s\r\n",
                description
            );
        }
    };

    Serial.printf(
        "\r\n"
        "----------------------------------------\r\n"
        "Configuration Failure and Interruption Tests\r\n"
        "----------------------------------------\r\n"
    );

    // ========================================
    // Test fixture
    // ========================================

    struct TestFixture
    {
        ApplicationConfig source;
        ApplicationConfig destination;
        ValidationResult validation;
    };

    std::unique_ptr<TestFixture> fixture(
        new (std::nothrow) TestFixture{}
    );

    check(
        fixture != nullptr,
        "Failure test fixture allocated"
    );

    if (!fixture)
    {
        return false;
    }

    // ========================================
    // Local filesystem helpers
    // ========================================

    const auto removePath =
        [](const char* path)
    {
        if (!LittleFS.exists(path))
        {
            return true;
        }

        File file = LittleFS.open(
            path,
            FILE_READ
        );

        if (!file)
        {
            return false;
        }

        const bool directory =
            file.isDirectory();

        file.close();

        return directory
            ? LittleFS.rmdir(path)
            : LittleFS.remove(path);
    };

    const auto cleanPaths = [&]()
    {
        const bool primaryRemoved =
            removePath(PrimaryPath);

        const bool backupRemoved =
            removePath(BackupPath);

        const bool temporaryRemoved =
            removePath(TemporaryPath);

        return primaryRemoved &&
               backupRemoved &&
               temporaryRemoved;
    };

    check(
        cleanPaths(),
        "Failure test paths available"
    );

    if (failed != 0)
    {
        return false;
    }

    const auto prepareConfiguration =
        [](ApplicationConfig& configuration,
           const char* name)
    {
        ConfigurationDefaults::apply(
            configuration,
            ConfigurationProfile::Production
        );

        snprintf(
            configuration.device.name,
            sizeof(configuration.device.name),
            "%s",
            name
        );
    };

    const auto writeValidConfiguration =
        [&](const char* path,
            const char* name)
    {
        prepareConfiguration(
            fixture->source,
            name
        );

        return save(
            path,
            fixture->source,
            registry,
            fixture->validation
        ) == Result::Success;
    };

    const auto writeCorruptedConfiguration =
        [](const char* path)
    {
        constexpr char Content[] =
            "{\"schemaVersion\":1,\"device\":";

        File file = LittleFS.open(
            path,
            FILE_WRITE
        );

        if (!file)
        {
            return false;
        }

        const size_t written =
            file.write(
                reinterpret_cast<const uint8_t*>(
                    Content
                ),
                sizeof(Content) - 1
            );

        file.flush();

        const bool success =
            written == sizeof(Content) - 1 &&
            file.getWriteError() == 0;

        file.close();

        return success;
    };

    const auto prepareDestination = [&]()
    {
        prepareConfiguration(
            fixture->destination,
            "TRANSACTION SENTINEL"
        );

        fixture->destination.display
            .brightness.manualPercent = 42;
    };

    // ========================================
    // Exact filesystem snapshots
    // ========================================

    struct FileSnapshot
    {
        bool exists = false;
        bool directory = false;
        String content;
    };

    const auto captureFile =
        [](const char* path,
           FileSnapshot& snapshot)
    {
        snapshot.exists =
            LittleFS.exists(path);

        snapshot.directory = false;
        snapshot.content = "";

        if (!snapshot.exists)
        {
            return true;
        }

        File file = LittleFS.open(
            path,
            FILE_READ
        );

        if (!file)
        {
            return false;
        }

        snapshot.directory =
            file.isDirectory();

        if (snapshot.directory)
        {
            file.close();

            return true;
        }

        const size_t size = file.size();

        if (size >
            ConfigurationLimits::MaxConfigurationFileSize)
        {
            file.close();

            return false;
        }

        if (size > 0 &&
            !snapshot.content.reserve(size))
        {
            file.close();

            return false;
        }

        uint8_t buffer[256];

        size_t remaining = size;

        while (remaining > 0)
        {
            const size_t requested =
                remaining < sizeof(buffer)
                    ? remaining
                    : sizeof(buffer);

            const size_t bytesRead =
                file.read(
                    buffer,
                    requested
                );

            if (bytesRead != requested)
            {
                file.close();

                return false;
            }

            if (!snapshot.content.concat(
                    reinterpret_cast<const char*>(
                        buffer
                    ),
                    bytesRead))
            {
                file.close();

                return false;
            }

            remaining -= bytesRead;
        }

        file.close();

        return snapshot.content.length() == size;
    };

    const auto fileUnchanged =
        [&](const char* path,
            const FileSnapshot& expected)
    {
        FileSnapshot actual;

        if (!captureFile(path, actual))
        {
            return false;
        }

        return
            actual.exists == expected.exists &&
            actual.directory == expected.directory &&
            actual.content.length() ==
                expected.content.length() &&
            memcmp(
                actual.content.c_str(),
                expected.content.c_str(),
                expected.content.length()
            ) == 0;
    };

    const auto configurationMatches =
        [&](const char* path,
            const char* expectedName)
    {
        prepareConfiguration(
            fixture->source,
            expectedName
        );

        const Result result =
            load(
                path,
                fixture->destination,
                registry,
                fixture->validation
            );

        if (result != Result::Success)
        {
            return false;
        }

        return compareConfigurations(
            fixture->source,
            fixture->destination
        ) == Result::Success;
    };

    // ========================================
    // Filesystem state preparation
    // ========================================

    enum class FileState : uint8_t
    {
        Missing,
        ConfigurationA,
        ConfigurationB,
        ConfigurationC,
        Corrupted,
        Directory
    };

    const auto prepareFile =
        [&](const char* path,
            FileState state)
    {
        if (!removePath(path))
        {
            return false;
        }

        switch (state)
        {
            case FileState::Missing:

                return true;

            case FileState::ConfigurationA:

                return writeValidConfiguration(
                    path,
                    "Configuration A"
                );

            case FileState::ConfigurationB:

                return writeValidConfiguration(
                    path,
                    "Configuration B"
                );

            case FileState::ConfigurationC:

                return writeValidConfiguration(
                    path,
                    "Configuration C"
                );

            case FileState::Corrupted:

                return writeCorruptedConfiguration(
                    path
                );

            case FileState::Directory:

                return LittleFS.mkdir(path);
        }

        return false;
    };

    // ========================================
    // Interrupted save scenarios
    // ========================================

    struct InterruptionScenario
    {
        const char* description;

        FileState primary;
        FileState backup;
        FileState temporary;

        const char* expectedRecovery;
        const char* expectedBackupAfterSave;
    };

    const InterruptionScenario interruptions[] =
    {
        {
            "Before save",
            FileState::ConfigurationB,
            FileState::ConfigurationA,
            FileState::Missing,
            "Configuration B",
            "Configuration B"
        },
        {
            "Temporary configuration prepared",
            FileState::ConfigurationB,
            FileState::ConfigurationA,
            FileState::ConfigurationC,
            "Configuration B",
            "Configuration B"
        },
        {
            "Previous backup removed",
            FileState::ConfigurationB,
            FileState::Missing,
            FileState::ConfigurationC,
            "Configuration B",
            "Configuration B"
        },
        {
            "Primary rotated to backup",
            FileState::Missing,
            FileState::ConfigurationB,
            FileState::ConfigurationC,
            "Configuration B",
            "Configuration B"
        },
        {
            "New primary committed",
            FileState::ConfigurationC,
            FileState::ConfigurationB,
            FileState::Missing,
            "Configuration C",
            "Configuration C"
        }
    };

    for (const auto& scenario : interruptions)
    {
        Serial.printf(
            "\r\n[INTERRUPTION TEST] %s\r\n",
            scenario.description
        );

        const bool prepared =
            prepareFile(
                PrimaryPath,
                scenario.primary
            ) &&
            prepareFile(
                BackupPath,
                scenario.backup
            ) &&
            prepareFile(
                TemporaryPath,
                scenario.temporary
            );

        check(
            prepared,
            "Interrupted filesystem state prepared"
        );

        if (!prepared)
        {
            continue;
        }

        FileSnapshot primarySnapshot;
        FileSnapshot backupSnapshot;
        FileSnapshot temporarySnapshot;

        const bool captured =
            captureFile(
                PrimaryPath,
                primarySnapshot
            ) &&
            captureFile(
                BackupPath,
                backupSnapshot
            ) &&
            captureFile(
                TemporaryPath,
                temporarySnapshot
            );

        check(
            captured,
            "Interrupted file snapshots captured"
        );

        if (!captured)
        {
            continue;
        }

        // Recover the last committed configuration.

        prepareDestination();

        const Result recoveryResult =
            loadConfigurationWithRecovery(
                *this,
                PrimaryPath,
                BackupPath,
                fixture->destination,
                registry,
                fixture->validation
            );

        check(
            recoveryResult == Result::Success,
            "Interrupted configuration recovered"
        );

        check(
            fixture->validation.isValid(),
            "Recovered configuration has no errors"
        );

        prepareConfiguration(
            fixture->source,
            scenario.expectedRecovery
        );

        check(
            recoveryResult == Result::Success &&
            compareConfigurations(
                fixture->source,
                fixture->destination
            ) == Result::Success,
            "Correct committed configuration recovered"
        );

        // Recovery must be read-only.

        check(
            fileUnchanged(
                PrimaryPath,
                primarySnapshot
            ),
            "Recovery preserves primary file"
        );

        check(
            fileUnchanged(
                BackupPath,
                backupSnapshot
            ),
            "Recovery preserves backup file"
        );

        check(
            fileUnchanged(
                TemporaryPath,
                temporarySnapshot
            ),
            "Recovery preserves temporary file"
        );

        // Continue with a completely new candidate D.
        // An abandoned candidate C must not be committed.

        prepareConfiguration(
            fixture->source,
            "Configuration D"
        );

        const Result saveResult =
            saveConfigurationSafely(
                *this,
                PrimaryPath,
                BackupPath,
                TemporaryPath,
                fixture->source,
                registry,
                fixture->validation
            );

        check(
            saveResult == Result::Success,
            "Subsequent save succeeds"
        );

        check(
            fixture->validation.isValid(),
            "Subsequent save has no validation errors"
        );

        check(
            configurationMatches(
                PrimaryPath,
                "Configuration D"
            ),
            "New candidate D committed"
        );

        check(
            configurationMatches(
                BackupPath,
                scenario.expectedBackupAfterSave
            ),
            "Correct previous configuration preserved"
        );

        check(
            !LittleFS.exists(TemporaryPath),
            "Temporary file consumed after commit"
        );
    }

    // ========================================
    // First-ever interrupted save
    // ========================================

    Serial.printf(
        "\r\n[INTERRUPTION TEST] "
        "First save interrupted before commit\r\n"
    );

    const bool firstSavePrepared =
        prepareFile(
            PrimaryPath,
            FileState::Missing
        ) &&
        prepareFile(
            BackupPath,
            FileState::Missing
        ) &&
        prepareFile(
            TemporaryPath,
            FileState::ConfigurationC
        );

    check(
        firstSavePrepared,
        "First-save interruption prepared"
    );

    if (firstSavePrepared)
    {
        FileSnapshot temporarySnapshot;

        const bool captured =
            captureFile(
                TemporaryPath,
                temporarySnapshot
            );

        check(
            captured,
            "First-save temporary snapshot captured"
        );

        if (captured)
        {
            prepareDestination();

            fixture->source =
                fixture->destination;

            const Result recoveryResult =
                loadConfigurationWithRecovery(
                    *this,
                    PrimaryPath,
                    BackupPath,
                    fixture->destination,
                    registry,
                    fixture->validation
                );

            check(
                recoveryResult == Result::FileNotFound,
                "No committed configuration found"
            );

            check(
                fixture->validation.isValid(),
                "Missing committed files report no errors"
            );

            check(
                compareConfigurations(
                    fixture->source,
                    fixture->destination
                ) == Result::Success,
                "First-save recovery preserves destination"
            );

            check(
                !LittleFS.exists(PrimaryPath) &&
                !LittleFS.exists(BackupPath),
                "Recovery creates no committed files"
            );

            check(
                fileUnchanged(
                    TemporaryPath,
                    temporarySnapshot
                ),
                "Abandoned first candidate preserved"
            );

            prepareConfiguration(
                fixture->source,
                "Configuration D"
            );

            const Result saveResult =
                saveConfigurationSafely(
                    *this,
                    PrimaryPath,
                    BackupPath,
                    TemporaryPath,
                    fixture->source,
                    registry,
                    fixture->validation
                );

            check(
                saveResult == Result::Success,
                "First committed save can continue"
            );

            check(
                fixture->validation.isValid(),
                "First committed save has no errors"
            );

            check(
                configurationMatches(
                    PrimaryPath,
                    "Configuration D"
                ),
                "New first configuration committed"
            );

            check(
                !LittleFS.exists(BackupPath),
                "First committed save creates no backup"
            );

            check(
                !LittleFS.exists(TemporaryPath),
                "Abandoned first candidate consumed"
            );
        }
    }

    // ========================================
    // Rejected save scenarios
    // ========================================

    struct FailureScenario
    {
        const char* description;

        FileState primary;
        FileState backup;
        FileState temporary;

        Result expectedResult;
    };

    const FailureScenario failures[] =
    {
        {
            "Both committed configurations corrupted",
            FileState::Corrupted,
            FileState::Corrupted,
            FileState::ConfigurationC,
            Result::RecoveryRequired
        },
        {
            "Corrupted primary, missing backup",
            FileState::Corrupted,
            FileState::Missing,
            FileState::ConfigurationC,
            Result::RecoveryRequired
        },
        {
            "Missing primary, corrupted backup",
            FileState::Missing,
            FileState::Corrupted,
            FileState::ConfigurationC,
            Result::RecoveryRequired
        },
        {
            "Primary path is a directory",
            FileState::Directory,
            FileState::ConfigurationB,
            FileState::ConfigurationC,
            Result::InvalidPath
        },
        {
            "Backup path is a directory",
            FileState::ConfigurationB,
            FileState::Directory,
            FileState::ConfigurationC,
            Result::InvalidPath
        },
        {
            "Temporary path is a directory",
            FileState::ConfigurationB,
            FileState::ConfigurationA,
            FileState::Directory,
            Result::InvalidPath
        }
    };

    for (const auto& scenario : failures)
    {
        Serial.printf(
            "\r\n[FAILURE TEST] %s\r\n",
            scenario.description
        );

        const bool prepared =
            prepareFile(
                PrimaryPath,
                scenario.primary
            ) &&
            prepareFile(
                BackupPath,
                scenario.backup
            ) &&
            prepareFile(
                TemporaryPath,
                scenario.temporary
            );

        check(
            prepared,
            "Failure scenario prepared"
        );

        if (!prepared)
        {
            continue;
        }

        FileSnapshot primarySnapshot;
        FileSnapshot backupSnapshot;
        FileSnapshot temporarySnapshot;

        const bool captured =
            captureFile(
                PrimaryPath,
                primarySnapshot
            ) &&
            captureFile(
                BackupPath,
                backupSnapshot
            ) &&
            captureFile(
                TemporaryPath,
                temporarySnapshot
            );

        check(
            captured,
            "Failure scenario snapshots captured"
        );

        if (!captured)
        {
            continue;
        }

        prepareConfiguration(
            fixture->source,
            "Configuration D"
        );

        const Result saveResult =
            saveConfigurationSafely(
                *this,
                PrimaryPath,
                BackupPath,
                TemporaryPath,
                fixture->source,
                registry,
                fixture->validation
            );

        check(
            saveResult == scenario.expectedResult,
            "Save returns expected failure result"
        );

        if (saveResult != scenario.expectedResult)
        {
            Serial.printf(
                "[FAILURE TEST] Expected result: %u, "
                "actual result: %u\r\n",
                static_cast<unsigned>(
                    scenario.expectedResult
                ),
                static_cast<unsigned>(
                    saveResult
                )
            );
        }

        check(
            fileUnchanged(
                PrimaryPath,
                primarySnapshot
            ),
            "Rejected save preserves primary"
        );

        check(
            fileUnchanged(
                BackupPath,
                backupSnapshot
            ),
            "Rejected save preserves backup"
        );

        check(
            fileUnchanged(
                TemporaryPath,
                temporarySnapshot
            ),
            "Rejected save preserves temporary file"
        );
    }

    // ========================================
    // Unavailable storage
    // ========================================

    Serial.printf(
        "\r\n[FAILURE TEST] Storage unavailable\r\n"
    );

    const bool unavailablePrepared =
        prepareFile(
            PrimaryPath,
            FileState::ConfigurationB
        ) &&
        prepareFile(
            BackupPath,
            FileState::ConfigurationA
        ) &&
        prepareFile(
            TemporaryPath,
            FileState::ConfigurationC
        );

    check(
        unavailablePrepared,
        "Unavailable storage scenario prepared"
    );

    if (unavailablePrepared)
    {
        FileSnapshot primarySnapshot;
        FileSnapshot backupSnapshot;
        FileSnapshot temporarySnapshot;

        const bool captured =
            captureFile(
                PrimaryPath,
                primarySnapshot
            ) &&
            captureFile(
                BackupPath,
                backupSnapshot
            ) &&
            captureFile(
                TemporaryPath,
                temporarySnapshot
            );

        check(
            captured,
            "Unavailable storage snapshots captured"
        );

        if (captured)
        {
            ConfigurationStorage unavailableStorage;

            prepareConfiguration(
                fixture->source,
                "Configuration D"
            );

            const Result saveResult =
                saveConfigurationSafely(
                    unavailableStorage,
                    PrimaryPath,
                    BackupPath,
                    TemporaryPath,
                    fixture->source,
                    registry,
                    fixture->validation
                );

            check(
                saveResult == Result::StorageUnavailable,
                "Unavailable storage rejects safe save"
            );

            check(
                fixture->validation.isValid(),
                "Storage failure reports no validation errors"
            );

            check(
                fileUnchanged(
                    PrimaryPath,
                    primarySnapshot
                ),
                "Unavailable storage preserves primary"
            );

            check(
                fileUnchanged(
                    BackupPath,
                    backupSnapshot
                ),
                "Unavailable storage preserves backup"
            );

            check(
                fileUnchanged(
                    TemporaryPath,
                    temporarySnapshot
                ),
                "Unavailable storage preserves temporary file"
            );
        }
    }

    // ========================================
    // Cleanup
    // ========================================

    check(
        removePath(PrimaryPath),
        "Failure test primary removed"
    );

    check(
        removePath(BackupPath),
        "Failure test backup removed"
    );

    check(
        removePath(TemporaryPath),
        "Failure test temporary removed"
    );

    check(
        !LittleFS.exists(PrimaryPath) &&
        !LittleFS.exists(BackupPath) &&
        !LittleFS.exists(TemporaryPath),
        "No residual failure test files"
    );

    fixture.reset();

    Serial.printf(
        "[FAILURE TEST] %u passed, %u failed\r\n",
        passed,
        failed
    );

    return failed == 0;
}


#endif

#endif

#if DIAGNOSTICS_LEVEL >= 2

ConfigurationStorageResult
ConfigurationStorage::saveConfigurationForTest(
    const char* primaryPath,
    const char* backupPath,
    const char* temporaryPath,
    const ApplicationConfig& configuration,
    const ViewRegistry& registry,
    ValidationResult& validation)
{
    return saveConfigurationSafely(
        *this,
        primaryPath,
        backupPath,
        temporaryPath,
        configuration,
        registry,
        validation
    );
}

ConfigurationStorageResult
ConfigurationStorage::loadConfigurationForTest(
    const char* primaryPath,
    const char* backupPath,
    ApplicationConfig& configuration,
    const ViewRegistry& registry,
    ValidationResult& validation)
{
    return loadConfigurationWithRecovery(
        *this,
        primaryPath,
        backupPath,
        configuration,
        registry,
        validation
    );
}

#endif