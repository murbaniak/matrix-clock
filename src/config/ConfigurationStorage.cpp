#include "ConfigurationStorage.h"

#include "ApplicationConfig.h"
#include "ConfigurationLimits.h"
#include "ConfigurationSerializer.h"
#include "ConfigurationValidator.h"
#include "ValidationResult.h"

#include <Arduino.h>
#include <LittleFS.h>

#include <memory>
#include <new>
#include <string.h>

namespace
{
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
        explicit BoundedPrintBuffer(size_t capacity)
            : _buffer(
                new (std::nothrow) uint8_t[capacity]
            ),
            _capacity(capacity)
        {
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

ConfigurationStorageResult ConfigurationStorage::load(
    const char* path,
    ApplicationConfig& configuration,
    const ViewRegistry& registry,
    ValidationResult& validation)
{
    validation.clear();

    // --------------------------------------------
    // Storage availability
    // --------------------------------------------

    if (!_available)
    {
        return ConfigurationStorageResult::
            StorageUnavailable;
    }

    // --------------------------------------------
    // Path validation
    // --------------------------------------------

    if (!isValidPath(path))
    {
        return ConfigurationStorageResult::
            InvalidPath;
    }

    // --------------------------------------------
    // File existence
    // --------------------------------------------

    if (!LittleFS.exists(path))
    {
        return ConfigurationStorageResult::
            FileNotFound;
    }

    // --------------------------------------------
    // Open file
    // --------------------------------------------

    File file = LittleFS.open(
        path,
        FILE_READ
    );

    if (!file)
    {
        return ConfigurationStorageResult::
            FileOpenFailed;
    }

    if (file.isDirectory())
    {
        file.close();

        return ConfigurationStorageResult::
            InvalidPath;
    }

    // --------------------------------------------
    // File size validation
    // --------------------------------------------

    const size_t fileSize = file.size();

    if (fileSize == 0)
    {
        file.close();

        return ConfigurationStorageResult::
            EmptyFile;
    }

    if (
        fileSize >
        ConfigurationLimits::MaxConfigurationFileSize
    )
    {
        file.close();

        return ConfigurationStorageResult::
            FileTooLarge;
    }

    // --------------------------------------------
    // Allocate temporary configuration
    // --------------------------------------------

    std::unique_ptr<ApplicationConfig> candidate(
        new (std::nothrow) ApplicationConfig{}
    );

    if (!candidate)
    {
        file.close();

        return ConfigurationStorageResult::
            OutOfMemory;
    }

    // --------------------------------------------
    // Structural deserialization
    // --------------------------------------------

    const bool deserialized =
        ConfigurationSerializer::deserialize(
            file,
            *candidate,
            validation
        );

    file.close();

    if (!deserialized)
    {
        if (containsOutOfMemoryError(validation))
        {
            return ConfigurationStorageResult::
                OutOfMemory;
        }

        return ConfigurationStorageResult::
            DeserializationFailed;
    }

    // --------------------------------------------
    // Semantic and referential validation
    // --------------------------------------------

    ConfigurationValidator::validate(
        *candidate,
        registry,
        validation
    );

    if (!validation.isValid())
    {
        return ConfigurationStorageResult::
            ValidationFailed;
    }

    // --------------------------------------------
    // Commit validated candidate
    // --------------------------------------------

    configuration = *candidate;

    return ConfigurationStorageResult::Success;
}

ConfigurationStorageResult ConfigurationStorage::save(
    const char* path,
    const ApplicationConfig& configuration,
    const ViewRegistry& registry,
    ValidationResult& validation)
{
    validation.clear();

    // --------------------------------------------
    // Storage availability
    // --------------------------------------------

    if (!_available)
    {
        return ConfigurationStorageResult::
            StorageUnavailable;
    }

    // --------------------------------------------
    // Path validation
    // --------------------------------------------

    if (!isValidPath(path))
    {
        return ConfigurationStorageResult::
            InvalidPath;
    }

    // --------------------------------------------
    // Semantic and referential validation
    // --------------------------------------------

    ConfigurationValidator::validate(
        configuration,
        registry,
        validation
    );

    if (!validation.isValid())
    {
        return ConfigurationStorageResult::
            ValidationFailed;
    }

    // --------------------------------------------
    // Allocate bounded serialization buffer
    // --------------------------------------------

    BoundedPrintBuffer buffer(
        ConfigurationLimits::
            MaxConfigurationFileSize
    );

    if (!buffer.isReady())
    {
        return ConfigurationStorageResult::
            OutOfMemory;
    }

    // --------------------------------------------
    // Serialize configuration
    // --------------------------------------------

    const bool serialized =
        ConfigurationSerializer::serialize(
            configuration,
            buffer,
            true
        );

    // Check overflow before the generic
    // serialization result.

    if (buffer.hasOverflowed())
    {
        return ConfigurationStorageResult::
            FileTooLarge;
    }

    if (
        !serialized ||
        buffer.getWriteError() != 0 ||
        buffer.size() == 0
    )
    {
        return ConfigurationStorageResult::
            SerializationFailed;
    }

    // Defensive size check.

    if (
        buffer.size() >
        ConfigurationLimits::
            MaxConfigurationFileSize
    )
    {
        return ConfigurationStorageResult::
            FileTooLarge;
    }

    // --------------------------------------------
    // Reject directory destinations
    // --------------------------------------------

    if (LittleFS.exists(path))
    {
        File existing = LittleFS.open(
            path,
            FILE_READ
        );

        if (!existing)
        {
            return ConfigurationStorageResult::
                FileOpenFailed;
        }

        const bool isDirectory =
            existing.isDirectory();

        existing.close();

        if (isDirectory)
        {
            return ConfigurationStorageResult::
                InvalidPath;
        }
    }

    // --------------------------------------------
    // Open destination file
    // --------------------------------------------
    //
    // WARNING:
    //
    // FILE_WRITE may truncate an existing file.
    // All validation and serialization must have
    // completed successfully before this point.
    //
    // Transactional file replacement is introduced
    // in Step 23.7.
    // --------------------------------------------

    File file = LittleFS.open(
        path,
        FILE_WRITE
    );

    if (!file)
    {
        return ConfigurationStorageResult::
            FileOpenFailed;
    }

    // --------------------------------------------
    // Write serialized configuration
    // --------------------------------------------

    const size_t expectedSize = buffer.size();

    const size_t written = file.write(
        buffer.data(),
        expectedSize
    );

    file.flush();

    const bool writeError =
        file.getWriteError() != 0;

    file.close();

    if (
        written != expectedSize ||
        writeError
    )
    {
        return ConfigurationStorageResult::
            FileWriteFailed;
    }

    // --------------------------------------------
    // Verify persisted file size
    // --------------------------------------------

    File verification = LittleFS.open(
        path,
        FILE_READ
    );

    if (!verification)
    {
        return ConfigurationStorageResult::
            FileOpenFailed;
    }

    const bool validFile =
        !verification.isDirectory() &&
        verification.size() == expectedSize;

    verification.close();

    if (!validFile)
    {
        return ConfigurationStorageResult::
            FileWriteFailed;
    }

    return ConfigurationStorageResult::Success;
}

#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS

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

            Serial.printf(
                "[PASS] %s\r\n",
                description
            );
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

    Serial.println(
        "----------------------------------------"
    );

    Serial.println(
        "Bounded Serialization Buffer Tests"
    );

    Serial.println(
        "----------------------------------------"
    );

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

    Serial.printf(
        "[BUFFER TEST] %u passed, %u failed\r\n",
        passed,
        failed
    );

    return failed == 0;
}

#endif