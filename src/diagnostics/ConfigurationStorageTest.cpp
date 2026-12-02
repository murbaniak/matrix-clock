#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS

#include <Arduino.h>
#include <LittleFS.h>
#include <string.h>
#include <memory>
#include <new>

#include <esp_heap_caps.h>

#include "ConfigurationStorageTest.h"
#include "../config/ApplicationConfig.h"
#include "../config/ConfigurationStorage.h"
#include "../config/ConfigurationDefaults.h"
#include "../config/ConfigurationLimits.h"
#include "../config/ConfigurationSerializer.h"
#include "../config/ValidationResult.h"



namespace
{

    class StringPrint final : public Print
    {
    public:
        explicit StringPrint(String& destination)
            : _destination(destination)
        {
        }

        size_t write(uint8_t value) override
        {
            return _destination.concat(
                static_cast<char>(value)
            ) ? 1 : 0;
        }

        size_t write(
            const uint8_t* buffer,
            size_t size) override
        {
            return _destination.concat(
                reinterpret_cast<const char*>(buffer),
                size
            ) ? size : 0;
        }

    private:
        String& _destination;
    };

    constexpr char TestFilePath[] =
        "/storage-test.tmp";

    constexpr char RenamedFilePath[] =
        "/storage-test-renamed.tmp";

    constexpr char TestContent[] =
        "Matrix Clock LittleFS Test";

    constexpr size_t TestContentLength =
        sizeof(TestContent) - 1;

    struct TestStatistics
    {
        unsigned passed = 0;
        unsigned failed = 0;
    };

    void check(
        TestStatistics& statistics,
        bool condition,
        const char* description)
    {
        if (condition)
        {
            ++statistics.passed;
        }
        else
        {
            ++statistics.failed;
        }

        Serial.printf(
            "[%s] %s\r\n",
            condition ? "PASS" : "FAIL",
            description
        );
    }

    bool removeIfExists(const char* path)
    {
        return !LittleFS.exists(path) ||
               LittleFS.remove(path);
    }

    bool cleanTestFiles()
    {
        const bool originalRemoved =
            removeIfExists(TestFilePath);

        const bool renamedRemoved =
            removeIfExists(RenamedFilePath);

        return originalRemoved &&
               renamedRemoved;
    }

    void testUnavailableStorage(
        TestStatistics& statistics)
    {
        ConfigurationStorage storage;

        check(
            statistics,
            !storage.isAvailable(),
            "New storage instance is unavailable"
        );

        check(
            statistics,
            storage.getTotalBytes() == 0,
            "Unavailable storage total is zero"
        );

        check(
            statistics,
            storage.getUsedBytes() == 0,
            "Unavailable storage used is zero"
        );

        check(
            statistics,
            storage.getFreeBytes() == 0,
            "Unavailable storage free is zero"
        );
    }

    struct HeapSnapshot
    {
        uint32_t freeBytes;
        uint32_t minimumFreeBytes;
        uint32_t largestFreeBlock;
    };

    HeapSnapshot captureHeapSnapshot()
    {
        return
        {
            ESP.getFreeHeap(),

            ESP.getMinFreeHeap(),

            static_cast<uint32_t>(
                heap_caps_get_largest_free_block(
                    MALLOC_CAP_8BIT
                )
            )
        };
    }

    void printHeapSnapshot(
        const char* description,
        const HeapSnapshot& snapshot)
    {
        Serial.printf(
            "[HEAP] %-26s "
            "Free: %u, Min: %u, Largest: %u\r\n",

            description,

            static_cast<unsigned>(
                snapshot.freeBytes
            ),

            static_cast<unsigned>(
                snapshot.minimumFreeBytes
            ),

            static_cast<unsigned>(
                snapshot.largestFreeBlock
            )
        );
    }

    void printHeapDifference(
        const HeapSnapshot& before,
        const HeapSnapshot& after)
    {
        const int32_t freeDifference =
            static_cast<int32_t>(after.freeBytes) -
            static_cast<int32_t>(before.freeBytes);

        const int32_t largestDifference =
            static_cast<int32_t>(after.largestFreeBlock) -
            static_cast<int32_t>(before.largestFreeBlock);

        Serial.printf(
            "[HEAP] Free heap change: %+ld bytes\r\n",
            static_cast<long>(freeDifference)
        );

        Serial.printf(
            "[HEAP] Largest block change: %+ld bytes\r\n",
            static_cast<long>(largestDifference)
        );
    }


    void testStorageCapacity(
        ConfigurationStorage& storage,
        TestStatistics& statistics)
    {
        const size_t total =
            storage.getTotalBytes();

        const size_t used =
            storage.getUsedBytes();

        const size_t free =
            storage.getFreeBytes();

        check(
            statistics,
            storage.isAvailable(),
            "Storage is available"
        );

        check(
            statistics,
            storage.begin(),
            "Repeated initialization succeeds"
        );

        check(
            statistics,
            total > 0,
            "Filesystem capacity is positive"
        );

        check(
            statistics,
            used <= total,
            "Used storage does not exceed capacity"
        );

        check(
            statistics,
            free <= total &&
            used <= total &&
            free == total - used,
            "Filesystem statistics are consistent"
        );
    }

    void testFileOperations(
        TestStatistics& statistics)
    {
        const bool cleaned =
            cleanTestFiles();

        check(
            statistics,
            cleaned,
            "Previous test files removed"
        );

        if (!cleaned)
        {
            return;
        }

        // ----------------------------------------
        // Create and write
        // ----------------------------------------

        File file = LittleFS.open(
            TestFilePath,
            FILE_WRITE
        );

        const bool opened =
            static_cast<bool>(file);

        check(
            statistics,
            opened,
            "Test file opened for writing"
        );

        if (!opened)
        {
            return;
        }

        const size_t written =
            file.write(
                reinterpret_cast<const uint8_t*>(
                    TestContent
                ),
                TestContentLength
            );

        check(
            statistics,
            written == TestContentLength,
            "All test bytes written"
        );

        file.flush();
        file.close();

        check(
            statistics,
            LittleFS.exists(TestFilePath),
            "Written file exists"
        );

        // ----------------------------------------
        // Reopen and read
        // ----------------------------------------

        file = LittleFS.open(
            TestFilePath,
            FILE_READ
        );

        const bool reopened =
            static_cast<bool>(file);

        check(
            statistics,
            reopened,
            "Test file reopened for reading"
        );

        if (!reopened)
        {
            return;
        }

        check(
            statistics,
            file.size() == TestContentLength,
            "File size matches written content"
        );

        char buffer[sizeof(TestContent)] = {};

        const size_t bytesRead =
            file.read(
                reinterpret_cast<uint8_t*>(buffer),
                TestContentLength
            );

        check(
            statistics,
            bytesRead == TestContentLength,
            "All test bytes read"
        );

        check(
            statistics,
            bytesRead == TestContentLength &&
            memcmp(
                buffer,
                TestContent,
                TestContentLength
            ) == 0,
            "File content matches original content"
        );

        check(
            statistics,
            file.available() == 0,
            "End of file reached"
        );

        file.close();

        // ----------------------------------------
        // Rename
        // ----------------------------------------

        const bool renamed =
            LittleFS.rename(
                TestFilePath,
                RenamedFilePath
            );

        check(
            statistics,
            renamed,
            "Test file renamed"
        );

        if (!renamed)
        {
            return;
        }

        check(
            statistics,
            !LittleFS.exists(TestFilePath),
            "Original file path no longer exists"
        );

        check(
            statistics,
            LittleFS.exists(RenamedFilePath),
            "Renamed file exists"
        );

        // ----------------------------------------
        // Verify content after rename
        // ----------------------------------------

        file = LittleFS.open(
            RenamedFilePath,
            FILE_READ
        );

        const bool renamedOpened =
            static_cast<bool>(file);

        check(
            statistics,
            renamedOpened,
            "Renamed file opened"
        );

        if (!renamedOpened)
        {
            return;
        }

        memset(buffer, 0, sizeof(buffer));

        const size_t renamedBytesRead =
            file.read(
                reinterpret_cast<uint8_t*>(buffer),
                TestContentLength
            );

        check(
            statistics,
            renamedBytesRead == TestContentLength &&
            file.size() == TestContentLength &&
            memcmp(
                buffer,
                TestContent,
                TestContentLength
            ) == 0,
            "Renamed file content preserved"
        );

        file.close();

        // ----------------------------------------
        // Delete
        // ----------------------------------------

        check(
            statistics,
            LittleFS.remove(RenamedFilePath),
            "Renamed file removed"
        );

        check(
            statistics,
            !LittleFS.exists(RenamedFilePath),
            "Removed file no longer exists"
        );

        // ----------------------------------------
        // Missing file
        // ----------------------------------------

        file = LittleFS.open(
            RenamedFilePath,
            FILE_READ
        );

        check(
            statistics,
            !static_cast<bool>(file),
            "Opening missing file fails"
        );

        if (file)
        {
            file.close();
        }
    }

    constexpr char ConfigTestFilePath[] =
    "/config-test.json";

    struct StorageTestFixture
    {
        ApplicationConfig source;
        ApplicationConfig destination;
        ValidationResult validation;
    };

    bool writeRawConfiguration(
        const char* content,
        size_t length)
    {
        File file = LittleFS.open(
            ConfigTestFilePath,
            FILE_WRITE
        );

        if (!file)
        {
            return false;
        }

        const size_t written = file.write(
            reinterpret_cast<const uint8_t*>(content),
            length
        );

        file.flush();
        file.close();

        return written == length;
    }

    bool writeSerializedConfiguration(
        const ApplicationConfig& configuration)
    {
        File file = LittleFS.open(
            ConfigTestFilePath,
            FILE_WRITE
        );

        if (!file)
        {
            return false;
        }

        const bool serialized =
            ConfigurationSerializer::serialize(
                configuration,
                file,
                true
            );

        file.flush();
        file.close();

        return serialized;
    }

    bool writeOversizedConfiguration()
    {
        File file = LittleFS.open(
            ConfigTestFilePath,
            FILE_WRITE
        );

        if (!file)
        {
            return false;
        }

        uint8_t buffer[256];

        memset(buffer, ' ', sizeof(buffer));

        size_t remaining =
            ConfigurationLimits::
                MaxConfigurationFileSize + 1;

        bool success = true;

        while (remaining > 0)
        {
            const size_t chunk =
                remaining < sizeof(buffer)
                    ? remaining
                    : sizeof(buffer);

            if (file.write(buffer, chunk) != chunk)
            {
                success = false;
                break;
            }

            remaining -= chunk;
        }

        file.flush();
        file.close();

        return success;
    }

    void prepareLoadingDestination(
        StorageTestFixture& fixture)
    {
        ConfigurationDefaults::apply(
            fixture.destination,
            ConfigurationProfile::Production
        );

        strcpy(
            fixture.destination.device.name,
            "TRANSACTION SENTINEL"
        );

        fixture.destination.display
            .brightness.manualLevel = 42;
    }

    void testRejectedLoad(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        StorageTestFixture& fixture,
        TestStatistics& statistics,
        const char* path,
        ConfigurationStorageResult expected,
        bool expectValidationErrors,
        const char* description)
    {
        prepareLoadingDestination(fixture);

        // Compare canonical JSON rather than raw
        // structure memory, which may contain padding.

        String before;
        String after;

        StringPrint beforeOutput(before);
        StringPrint afterOutput(after);

        const bool beforeSerialized =
            ConfigurationSerializer::serialize(
                fixture.destination,
                beforeOutput,
                false
            );

        check(
            statistics,
            beforeSerialized,
            "Destination snapshot created"
        );

        if (!beforeSerialized)
        {
            return;
        }

        const ConfigurationStorageResult result =
            storage.load(
                path,
                fixture.destination,
                registry,
                fixture.validation
            );

        check(
            statistics,
            result == expected,
            description
        );

        if (result != expected)
        {
            Serial.printf(
                "[STORAGE TEST] Expected result: %u, "
                "actual: %u\r\n",
                static_cast<unsigned>(expected),
                static_cast<unsigned>(result)
            );
        }

        check(
            statistics,
            fixture.validation.isValid() ==
                !expectValidationErrors,
            "Validation result matches failure category"
        );

        const bool afterSerialized =
            ConfigurationSerializer::serialize(
                fixture.destination,
                afterOutput,
                false
            );

        check(
            statistics,
            afterSerialized && before == after,
            "Failed load leaves destination unchanged"
        );
    }

    void testSuccessfulConfigurationLoad(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        StorageTestFixture& fixture,
        TestStatistics& statistics)
    {
        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        strcpy(
            fixture.source.device.name,
            "Storage Test Clock"
        );

        fixture.source.display
            .brightness.manualLevel = 100;

        fixture.source.display
            .views.time.blinkColon = false;

        const bool prepared =
            writeSerializedConfiguration(
                fixture.source
            );

        check(
            statistics,
            prepared,
            "Valid configuration file prepared"
        );

        if (!prepared)
        {
            return;
        }

        prepareLoadingDestination(fixture);

        const ConfigurationStorageResult result =
            storage.load(
                ConfigTestFilePath,
                fixture.destination,
                registry,
                fixture.validation
            );

        check(
            statistics,
            result ==
                ConfigurationStorageResult::Success,
            "Valid configuration loaded successfully"
        );

        check(
            statistics,
            fixture.validation.isValid(),
            "Loaded configuration passes validation"
        );

        String expected;
        String actual;

        StringPrint expectedOutput(expected);
        StringPrint actualOutput(actual);

        const bool expectedSerialized =
            ConfigurationSerializer::serialize(
                fixture.source,
                expectedOutput,
                false
            );

        const bool actualSerialized =
            ConfigurationSerializer::serialize(
                fixture.destination,
                actualOutput,
                false
            );

        check(
            statistics,
            expectedSerialized &&
            actualSerialized &&
            expected == actual,
            "Loaded configuration matches source"
        );
    }
 
    void testConfigurationLoadingFailures(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        StorageTestFixture& fixture,
        TestStatistics& statistics)
    {
        // --------------------------------------------
        // Storage unavailable
        // --------------------------------------------

        ConfigurationStorage unavailableStorage;

        testRejectedLoad(
            unavailableStorage,
            registry,
            fixture,
            statistics,
            ConfigTestFilePath,
            ConfigurationStorageResult::
                StorageUnavailable,
            false,
            "Unavailable storage rejects loading"
        );

        // --------------------------------------------
        // Invalid paths
        // --------------------------------------------

        const char* invalidPaths[] =
        {
            nullptr,
            "",
            "/",
            "config-test.json",
            "/directory/config.json",
            "/.",
            "/.."
        };

        for (const char* path : invalidPaths)
        {
            testRejectedLoad(
                storage,
                registry,
                fixture,
                statistics,
                path,
                ConfigurationStorageResult::
                    InvalidPath,
                false,
                "Invalid configuration path rejected"
            );
        }

        // --------------------------------------------
        // Missing file
        // --------------------------------------------

        const bool removed =
            removeIfExists(ConfigTestFilePath);

        check(
            statistics,
            removed,
            "Configuration test file removed"
        );

        if (removed)
        {
            testRejectedLoad(
                storage,
                registry,
                fixture,
                statistics,
                ConfigTestFilePath,
                ConfigurationStorageResult::
                    FileNotFound,
                false,
                "Missing configuration file rejected"
            );
        }

        // --------------------------------------------
        // Empty file
        // --------------------------------------------

        const bool emptyPrepared =
            writeRawConfiguration("", 0);

        check(
            statistics,
            emptyPrepared,
            "Empty configuration file prepared"
        );

        if (emptyPrepared)
        {
            testRejectedLoad(
                storage,
                registry,
                fixture,
                statistics,
                ConfigTestFilePath,
                ConfigurationStorageResult::
                    EmptyFile,
                false,
                "Empty configuration file rejected"
            );
        }

        // --------------------------------------------
        // Oversized file
        // --------------------------------------------

        const bool oversizedPrepared =
            writeOversizedConfiguration();

        check(
            statistics,
            oversizedPrepared,
            "Oversized configuration file prepared"
        );

        if (oversizedPrepared)
        {
            testRejectedLoad(
                storage,
                registry,
                fixture,
                statistics,
                ConfigTestFilePath,
                ConfigurationStorageResult::
                    FileTooLarge,
                false,
                "Oversized configuration file rejected"
            );
        }

        // --------------------------------------------
        // Malformed JSON
        // --------------------------------------------

        constexpr char MalformedJson[] =
            "{\"schemaVersion\":";

        const bool malformedPrepared =
            writeRawConfiguration(
                MalformedJson,
                sizeof(MalformedJson) - 1
            );

        check(
            statistics,
            malformedPrepared,
            "Malformed JSON file prepared"
        );

        if (malformedPrepared)
        {
            testRejectedLoad(
                storage,
                registry,
                fixture,
                statistics,
                ConfigTestFilePath,
                ConfigurationStorageResult::
                    DeserializationFailed,
                true,
                "Malformed JSON rejected"
            );
        }

        // --------------------------------------------
        // Unsupported schema version
        // --------------------------------------------

        constexpr char UnsupportedSchema[] =
            "{\"schemaVersion\":65535}";

        const bool schemaPrepared =
            writeRawConfiguration(
                UnsupportedSchema,
                sizeof(UnsupportedSchema) - 1
            );

        check(
            statistics,
            schemaPrepared,
            "Unsupported schema file prepared"
        );

        if (schemaPrepared)
        {
            testRejectedLoad(
                storage,
                registry,
                fixture,
                statistics,
                ConfigTestFilePath,
                ConfigurationStorageResult::
                    DeserializationFailed,
                true,
                "Unsupported schema version rejected"
            );
        }

        // --------------------------------------------
        // Semantic validation failure
        // --------------------------------------------

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        fixture.source.display
            .brightness.minimumLevel = 200;

        fixture.source.display
            .brightness.maximumLevel = 100;

        const bool semanticPrepared =
            writeSerializedConfiguration(
                fixture.source
            );

        check(
            statistics,
            semanticPrepared,
            "Semantically invalid file prepared"
        );

        if (semanticPrepared)
        {
            testRejectedLoad(
                storage,
                registry,
                fixture,
                statistics,
                ConfigTestFilePath,
                ConfigurationStorageResult::
                    ValidationFailed,
                true,
                "Invalid brightness range rejected"
            );
        }

        // --------------------------------------------
        // Referential validation failure
        // --------------------------------------------

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        strcpy(
            fixture.source.display.sequence
                .entries[0].id,
            "unknown-view"
        );

        const bool referencePrepared =
            writeSerializedConfiguration(
                fixture.source
            );

        check(
            statistics,
            referencePrepared,
            "Unknown view configuration prepared"
        );

        if (referencePrepared)
        {
            testRejectedLoad(
                storage,
                registry,
                fixture,
                statistics,
                ConfigTestFilePath,
                ConfigurationStorageResult::
                    ValidationFailed,
                true,
                "Unknown view reference rejected"
            );
        }
    }

    void testConfigurationLoading(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        TestStatistics& statistics)
    {
        Serial.println();
        Serial.println(
            "----------------------------------------"
        );
        Serial.println(
            "Configuration Loading Tests"
        );
        Serial.println(
            "----------------------------------------"
        );

        // Never overwrite a pre-existing file that
        // might not belong to this diagnostic run.

        const bool testPathAvailable =
            !LittleFS.exists(ConfigTestFilePath);

        check(
            statistics,
            testPathAvailable,
            "Configuration test path is available"
        );

        if (!testPathAvailable)
        {
            return;
        }

        std::unique_ptr<StorageTestFixture> fixture(
            new (std::nothrow) StorageTestFixture{}
        );

        check(
            statistics,
            static_cast<bool>(fixture),
            "Loading test fixture allocated"
        );

        if (!fixture)
        {
            return;
        }

        testSuccessfulConfigurationLoad(
            storage,
            registry,
            *fixture,
            statistics
        );

        testConfigurationLoadingFailures(
            storage,
            registry,
            *fixture,
            statistics
        );

        // The preceding failure test populated
        // ValidationResult. A subsequent successful
        // load must clear those previous errors.

        testSuccessfulConfigurationLoad(
            storage,
            registry,
            *fixture,
            statistics
        );

        fixture.reset();

        check(
            statistics,
            removeIfExists(ConfigTestFilePath),
            "Configuration loading test file removed"
        );
    }

    bool readConfigurationTestFile(String& content)
    {
        content = "";

        File file = LittleFS.open(
            ConfigTestFilePath,
            FILE_READ
        );

        if (!file)
        {
            return false;
        }

        const size_t size = file.size();

        if (
            file.isDirectory() ||
            size == 0 ||
            size >
                ConfigurationLimits::
                    MaxConfigurationFileSize
        )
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
        bool success = true;

        while (remaining > 0)
        {
            const size_t chunk =
                remaining < sizeof(buffer)
                    ? remaining
                    : sizeof(buffer);

            const size_t bytesRead =
                file.read(buffer, chunk);

            if (bytesRead != chunk)
            {
                success = false;
                break;
            }

            if (!content.concat(
                    reinterpret_cast<const char*>(buffer),
                    bytesRead))
            {
                success = false;
                break;
            }

            remaining -= bytesRead;
        }

        file.close();

        return success &&
            remaining == 0 &&
            content.length() == size;
    }

    void testSuccessfulConfigurationSave(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        StorageTestFixture& fixture,
        TestStatistics& statistics)
    {
        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        strcpy(
            fixture.source.device.name,
            "Saved Matrix Clock"
        );

        fixture.source.display
            .brightness.manualLevel = 100;

        fixture.source.display
            .views.time.blinkColon = false;

        // --------------------------------------------
        // Save configuration
        // --------------------------------------------

        const ConfigurationStorageResult saveResult =
            storage.save(
                ConfigTestFilePath,
                fixture.source,
                registry,
                fixture.validation
            );

        check(
            statistics,
            saveResult ==
                ConfigurationStorageResult::Success,
            "Configuration saved successfully"
        );

        if (
            saveResult !=
            ConfigurationStorageResult::Success
        )
        {
            Serial.printf(
                "[STORAGE TEST] Save result: %u\r\n",
                static_cast<unsigned>(saveResult)
            );

            return;
        }

        check(
            statistics,
            fixture.validation.isValid(),
            "Saved configuration passes validation"
        );

        check(
            statistics,
            LittleFS.exists(ConfigTestFilePath),
            "Saved configuration file exists"
        );

        // --------------------------------------------
        // Verify exact persisted JSON
        // --------------------------------------------

        String expected;
        String actual;

        StringPrint expectedOutput(expected);

        const bool expectedSerialized =
            ConfigurationSerializer::serialize(
                fixture.source,
                expectedOutput,
                true
            );

        check(
            statistics,
            expectedSerialized,
            "Expected pretty JSON generated"
        );

        const bool fileRead =
            readConfigurationTestFile(actual);

        check(
            statistics,
            fileRead,
            "Saved configuration file read"
        );

        check(
            statistics,
            expectedSerialized &&
            fileRead &&
            expected == actual,
            "Persisted JSON matches serializer output"
        );

        check(
            statistics,
            fileRead &&
            actual.length() > 0 &&
            actual.length() <=
                ConfigurationLimits::
                    MaxConfigurationFileSize,
            "Saved file size is within limits"
        );

        Serial.printf(
            "[STORAGE TEST] Saved JSON size: %u bytes\r\n",
            static_cast<unsigned>(actual.length())
        );

        // --------------------------------------------
        // Load saved configuration
        // --------------------------------------------

        prepareLoadingDestination(fixture);

        const ConfigurationStorageResult loadResult =
            storage.load(
                ConfigTestFilePath,
                fixture.destination,
                registry,
                fixture.validation
            );

        check(
            statistics,
            loadResult ==
                ConfigurationStorageResult::Success,
            "Saved configuration loaded successfully"
        );

        check(
            statistics,
            fixture.validation.isValid(),
            "Restored configuration passes validation"
        );

        String restored;

        StringPrint restoredOutput(restored);

        const bool restoredSerialized =
            ConfigurationSerializer::serialize(
                fixture.destination,
                restoredOutput,
                true
            );

        check(
            statistics,
            expectedSerialized &&
            restoredSerialized &&
            expected == restored,
            "Save/load round trip preserves configuration"
        );
    }

    void testConfigurationOverwrite(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        StorageTestFixture& fixture,
        TestStatistics& statistics)
    {
        // --------------------------------------------
        // Create a larger initial configuration
        // --------------------------------------------

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        memset(
            fixture.source.display.views.scrolling.text,
            'X',
            sizeof(
                fixture.source.display.views.scrolling.text
            ) - 1
        );

        fixture.source.display.views.scrolling.text[
            sizeof(
                fixture.source.display.views.scrolling.text
            ) - 1
        ] = '\0';

        const ConfigurationStorageResult firstSave =
            storage.save(
                ConfigTestFilePath,
                fixture.source,
                registry,
                fixture.validation
            );

        check(
            statistics,
            firstSave ==
                ConfigurationStorageResult::Success,
            "Initial larger configuration saved"
        );

        if (
            firstSave !=
            ConfigurationStorageResult::Success
        )
        {
            return;
        }

        String before;

        const bool beforeRead =
            readConfigurationTestFile(before);

        check(
            statistics,
            beforeRead,
            "Initial configuration file read"
        );

        if (!beforeRead)
        {
            return;
        }

        // --------------------------------------------
        // Replace with a shorter configuration
        // --------------------------------------------

        strcpy(
            fixture.source.display.views.scrolling.text,
            "CLOCK"
        );

        strcpy(
            fixture.source.device.name,
            "Updated Clock"
        );

        const ConfigurationStorageResult secondSave =
            storage.save(
                ConfigTestFilePath,
                fixture.source,
                registry,
                fixture.validation
            );

        check(
            statistics,
            secondSave ==
                ConfigurationStorageResult::Success,
            "Existing configuration overwritten"
        );

        if (
            secondSave !=
            ConfigurationStorageResult::Success
        )
        {
            return;
        }

        String after;

        const bool afterRead =
            readConfigurationTestFile(after);

        check(
            statistics,
            afterRead,
            "Updated configuration file read"
        );

        check(
            statistics,
            afterRead &&
            after.length() < before.length(),
            "Overwritten file is correctly truncated"
        );

        String expected;

        StringPrint expectedOutput(expected);

        const bool serialized =
            ConfigurationSerializer::serialize(
                fixture.source,
                expectedOutput,
                true
            );

        check(
            statistics,
            serialized &&
            afterRead &&
            expected == after,
            "Overwritten file contains exact new JSON"
        );

        // --------------------------------------------
        // Verify overwritten file can be loaded
        // --------------------------------------------

        prepareLoadingDestination(fixture);

        const ConfigurationStorageResult loadResult =
            storage.load(
                ConfigTestFilePath,
                fixture.destination,
                registry,
                fixture.validation
            );

        check(
            statistics,
            loadResult ==
                ConfigurationStorageResult::Success,
            "Overwritten configuration loaded"
        );

        check(
            statistics,
            strcmp(
                fixture.destination.device.name,
                "Updated Clock"
            ) == 0 &&
            strcmp(
                fixture.destination.display
                    .views.scrolling.text,
                "CLOCK"
            ) == 0,
            "Updated configuration values restored"
        );
    }

    void testRejectedSave(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        StorageTestFixture& fixture,
        TestStatistics& statistics,
        const char* path,
        ConfigurationStorageResult expected,
        bool expectValidationErrors,
        const char* description)
    {
        String before;
        String after;

        const bool beforeRead =
            readConfigurationTestFile(before);

        check(
            statistics,
            beforeRead,
            "Existing file snapshot created"
        );

        if (!beforeRead)
        {
            return;
        }

        const ConfigurationStorageResult result =
            storage.save(
                path,
                fixture.source,
                registry,
                fixture.validation
            );

        check(
            statistics,
            result == expected,
            description
        );

        if (result != expected)
        {
            Serial.printf(
                "[STORAGE TEST] Expected result: %u, "
                "actual: %u\r\n",
                static_cast<unsigned>(expected),
                static_cast<unsigned>(result)
            );
        }

        check(
            statistics,
            fixture.validation.isValid() ==
                !expectValidationErrors,
            "Validation result matches save failure"
        );

        const bool afterRead =
            readConfigurationTestFile(after);

        check(
            statistics,
            afterRead && before == after,
            "Rejected save leaves existing file unchanged"
        );
    }

    void testConfigurationSavingFailures(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        StorageTestFixture& fixture,
        TestStatistics& statistics)
    {
        // --------------------------------------------
        // Prepare valid existing configuration
        // --------------------------------------------

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        const ConfigurationStorageResult initialSave =
            storage.save(
                ConfigTestFilePath,
                fixture.source,
                registry,
                fixture.validation
            );

        check(
            statistics,
            initialSave ==
                ConfigurationStorageResult::Success,
            "Existing valid configuration prepared"
        );

        if (
            initialSave !=
            ConfigurationStorageResult::Success
        )
        {
            return;
        }

        // --------------------------------------------
        // Semantic validation failure
        // --------------------------------------------

        fixture.source.display
            .brightness.minimumLevel = 200;

        fixture.source.display
            .brightness.maximumLevel = 100;

        testRejectedSave(
            storage,
            registry,
            fixture,
            statistics,
            ConfigTestFilePath,
            ConfigurationStorageResult::
                ValidationFailed,
            true,
            "Invalid brightness range rejected on save"
        );

        // --------------------------------------------
        // Referential validation failure
        // --------------------------------------------

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        strcpy(
            fixture.source.display.sequence
                .entries[0].id,
            "unknown-view"
        );

        testRejectedSave(
            storage,
            registry,
            fixture,
            statistics,
            ConfigTestFilePath,
            ConfigurationStorageResult::
                ValidationFailed,
            true,
            "Unknown view reference rejected on save"
        );

        // --------------------------------------------
        // Unavailable storage
        // --------------------------------------------

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        ConfigurationStorage unavailableStorage;

        testRejectedSave(
            unavailableStorage,
            registry,
            fixture,
            statistics,
            ConfigTestFilePath,
            ConfigurationStorageResult::
                StorageUnavailable,
            false,
            "Unavailable storage rejects saving"
        );

        // --------------------------------------------
        // Invalid path
        // --------------------------------------------

        testRejectedSave(
            storage,
            registry,
            fixture,
            statistics,
            nullptr,
            ConfigurationStorageResult::
                InvalidPath,
            false,
            "Null configuration path rejected on save"
        );

        // --------------------------------------------
        // Validation errors reset after failure
        // --------------------------------------------

        fixture.source.display
            .brightness.minimumLevel = 200;

        fixture.source.display
            .brightness.maximumLevel = 100;

        const ConfigurationStorageResult invalidSave =
            storage.save(
                ConfigTestFilePath,
                fixture.source,
                registry,
                fixture.validation
            );

        check(
            statistics,
            invalidSave ==
                ConfigurationStorageResult::
                    ValidationFailed &&
            !fixture.validation.isValid(),
            "Save validation errors populated"
        );

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        const ConfigurationStorageResult validSave =
            storage.save(
                ConfigTestFilePath,
                fixture.source,
                registry,
                fixture.validation
            );

        check(
            statistics,
            validSave ==
                ConfigurationStorageResult::Success,
            "Corrected configuration saved"
        );

        check(
            statistics,
            fixture.validation.isValid() &&
            fixture.validation.errorCount() == 0,
            "Previous save validation errors cleared"
        );
    }

    void testConfigurationSaving(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        TestStatistics& statistics)
    {
        Serial.println();

        Serial.println(
            "----------------------------------------"
        );

        Serial.println(
            "Configuration Saving Tests"
        );

        Serial.println(
            "----------------------------------------"
        );

        // Never overwrite a pre-existing file that
        // might not belong to this diagnostic run.

        const bool testPathAvailable =
            !LittleFS.exists(ConfigTestFilePath);

        check(
            statistics,
            testPathAvailable,
            "Configuration save test path is available"
        );

        if (!testPathAvailable)
        {
            return;
        }

        std::unique_ptr<StorageTestFixture> fixture(
            new (std::nothrow) StorageTestFixture{}
        );

        check(
            statistics,
            static_cast<bool>(fixture),
            "Saving test fixture allocated"
        );

        if (!fixture)
        {
            return;
        }

        testSuccessfulConfigurationSave(
            storage,
            registry,
            *fixture,
            statistics
        );

        testConfigurationOverwrite(
            storage,
            registry,
            *fixture,
            statistics
        );

        testConfigurationSavingFailures(
            storage,
            registry,
            *fixture,
            statistics
        );

        fixture.reset();

        check(
            statistics,
            removeIfExists(ConfigTestFilePath),
            "Configuration saving test file removed"
        );
    }

    template <size_t N>
    void fillStorageTestString(
        char (&destination)[N],
        char value)
    {
        memset(destination, value, N - 1);
        destination[N - 1] = '\0';
    }

    void applyMaximumStorageConfiguration(
        ApplicationConfig& configuration)
    {
        ConfigurationDefaults::apply(
            configuration,
            ConfigurationProfile::Production
        );

        fillStorageTestString(
            configuration.device.name,
            'D'
        );

        auto& wifi = configuration.services.wifi;

        wifi.enabled = true;

        fillStorageTestString(wifi.ssid, 'S');

        wifi.channel = 13;
        wifi.connectionTimeoutMs = UINT32_MAX;
        wifi.reconnectDelayMs = UINT32_MAX;

        auto& dateTime =
            configuration.services.dateTime;

        fillStorageTestString(
            dateTime.timezone,
            'T'
        );

        fillStorageTestString(
            dateTime.ntpServers[0],
            'A'
        );

        fillStorageTestString(
            dateTime.ntpServers[1],
            'B'
        );

        fillStorageTestString(
            dateTime.ntpServers[2],
            'C'
        );

        dateTime.syncIntervalMs = UINT32_MAX;

        configuration.services.presence
            .sensorAbsenceTimeoutSeconds =
                UINT16_MAX;

        auto& brightness =
            configuration.display.brightness;

        brightness.minimumLevel = 0;
        brightness.maximumLevel = 255;
        brightness.manualLevel = 255;
        brightness.fallbackLevel = 255;
        brightness.deadband = 255;
        brightness.transitionMs = UINT32_MAX;

        brightness.curvePointCount =
            ConfigurationLimits::
                MaxBrightnessCurvePoints;

        for (
            size_t i = 0;
            i < brightness.curvePointCount;
            ++i
        )
        {
            brightness.curve[i].lux =
                static_cast<float>(i * 100);

            brightness.curve[i].level =
                static_cast<uint8_t>(
                    i * 255 /
                    (brightness.curvePointCount - 1)
                );
        }

        auto& sequence =
            configuration.display.sequence;

        sequence.entryCount =
            ConfigurationLimits::
                MaxDisplaySequenceEntries;

        for (
            size_t i = 0;
            i < sequence.entryCount;
            ++i
        )
        {
            strcpy(sequence.entries[i].id, "time");

            sequence.entries[i].enabled = true;
            sequence.entries[i].durationMs =
                UINT32_MAX;
        }

        configuration.display.views.time.color =
            MatrixColor(255, 255, 255, 255);

        configuration.display.views.date.color =
            MatrixColors::Black;

        auto& scrolling =
            configuration.display.views.scrolling;

        fillStorageTestString(scrolling.text, 'X');

        scrolling.pixelsPerSecond = UINT16_MAX;
    }

    void testMaximumConfigurationPersistence(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        StorageTestFixture& fixture,
        TestStatistics& statistics)
    {
        applyMaximumStorageConfiguration(
            fixture.source
        );

        const auto saveResult = storage.save(
            ConfigTestFilePath,
            fixture.source,
            registry,
            fixture.validation
        );

        check(
            statistics,
            saveResult ==
                ConfigurationStorageResult::Success,
            "Maximum-capacity configuration saved"
        );

        if (
            saveResult !=
            ConfigurationStorageResult::Success
        )
        {
            return;
        }

        String persisted;

        const bool fileRead =
            readConfigurationTestFile(persisted);

        check(
            statistics,
            fileRead,
            "Maximum configuration file read"
        );

        check(
            statistics,
            fileRead &&
            persisted.length() > 0 &&
            persisted.length() <=
                ConfigurationLimits::
                    MaxConfigurationFileSize,
            "Maximum configuration fits storage limit"
        );

        Serial.printf(
            "[STORAGE TEST] Maximum JSON size: "
            "%u bytes\r\n",
            static_cast<unsigned>(persisted.length())
        );

        prepareLoadingDestination(fixture);

        const auto loadResult = storage.load(
            ConfigTestFilePath,
            fixture.destination,
            registry,
            fixture.validation
        );

        check(
            statistics,
            loadResult ==
                ConfigurationStorageResult::Success,
            "Maximum configuration loaded"
        );

        check(
            statistics,
            fixture.validation.isValid(),
            "Maximum configuration passes validation"
        );

        String restored;
        StringPrint restoredOutput(restored);

        const bool serialized =
            ConfigurationSerializer::serialize(
                fixture.destination,
                restoredOutput,
                true
            );

        check(
            statistics,
            serialized &&
            fileRead &&
            persisted == restored,
            "Maximum configuration round trip matches"
        );

        check(
            statistics,
            fixture.destination.display.sequence
                .entryCount ==
                    ConfigurationLimits::
                        MaxDisplaySequenceEntries,
            "Maximum sequence capacity restored"
        );

        check(
            statistics,
            fixture.destination.display.brightness
                .curvePointCount ==
                    ConfigurationLimits::
                        MaxBrightnessCurvePoints,
            "Maximum brightness curve restored"
        );

        check(
            statistics,
            strlen(
                fixture.destination.display.views
                    .scrolling.text
            ) ==
                ConfigurationLimits::
                    MaxScrollingTextLength,
            "Maximum scrolling text restored"
        );
    }

    bool writePaddedConfiguration(
        const ApplicationConfig& configuration,
        size_t targetSize)
    {
        File file = LittleFS.open(
            ConfigTestFilePath,
            FILE_WRITE
        );

        if (!file)
        {
            return false;
        }

        if (!ConfigurationSerializer::serialize(
                configuration,
                file,
                false))
        {
            file.close();
            return false;
        }

        const size_t jsonSize = file.position();

        if (jsonSize > targetSize)
        {
            file.close();
            return false;
        }

        uint8_t padding[256];

        memset(padding, ' ', sizeof(padding));

        size_t remaining = targetSize - jsonSize;

        while (remaining > 0)
        {
            const size_t chunk =
                remaining < sizeof(padding)
                    ? remaining
                    : sizeof(padding);

            if (file.write(padding, chunk) != chunk)
            {
                file.close();
                return false;
            }

            remaining -= chunk;
        }

        file.flush();
        file.close();

        File verification = LittleFS.open(
            ConfigTestFilePath,
            FILE_READ
        );

        if (!verification)
        {
            return false;
        }

        const bool correctSize =
            verification.size() == targetSize;

        verification.close();

        return correctSize;
    }

    void testConfigurationFileSizeBoundaries(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        StorageTestFixture& fixture,
        TestStatistics& statistics)
    {
        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        constexpr size_t limit =
            ConfigurationLimits::
                MaxConfigurationFileSize;

        const size_t acceptedSizes[] =
        {
            limit - 1,
            limit
        };

        String expected;
        StringPrint expectedOutput(expected);

        const bool expectedSerialized =
            ConfigurationSerializer::serialize(
                fixture.source,
                expectedOutput,
                false
            );

        check(
            statistics,
            expectedSerialized,
            "Boundary test reference JSON created"
        );

        if (!expectedSerialized)
        {
            return;
        }

        for (size_t targetSize : acceptedSizes)
        {
            Serial.printf(
                "[STORAGE TEST] Testing %u-byte file\r\n",
                static_cast<unsigned>(targetSize)
            );

            const bool prepared =
                writePaddedConfiguration(
                    fixture.source,
                    targetSize
                );

            check(
                statistics,
                prepared,
                "Exact-size configuration file prepared"
            );

            if (!prepared)
            {
                continue;
            }

            prepareLoadingDestination(fixture);

            const auto result = storage.load(
                ConfigTestFilePath,
                fixture.destination,
                registry,
                fixture.validation
            );

            check(
                statistics,
                result ==
                    ConfigurationStorageResult::Success,
                "Configuration within size limit accepted"
            );

            check(
                statistics,
                fixture.validation.isValid(),
                "Boundary configuration passes validation"
            );

            String actual;
            StringPrint actualOutput(actual);

            const bool serialized =
                ConfigurationSerializer::serialize(
                    fixture.destination,
                    actualOutput,
                    false
                );

            check(
                statistics,
                serialized && expected == actual,
                "Boundary configuration content preserved"
            );
        }

        const bool oversizedPrepared =
            writePaddedConfiguration(
                fixture.source,
                limit + 1
            );

        check(
            statistics,
            oversizedPrepared,
            "Valid JSON exceeding limit by one byte prepared"
        );

        if (oversizedPrepared)
        {
            testRejectedLoad(
                storage,
                registry,
                fixture,
                statistics,
                ConfigTestFilePath,
                ConfigurationStorageResult::FileTooLarge,
                false,
                "File exceeding limit by one byte rejected"
            );
        }
    } 

    void testInvalidConfigurationSavePaths(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        StorageTestFixture& fixture,
        TestStatistics& statistics)
    {
        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        const auto initialSave = storage.save(
            ConfigTestFilePath,
            fixture.source,
            registry,
            fixture.validation
        );

        check(
            statistics,
            initialSave ==
                ConfigurationStorageResult::Success,
            "Valid file prepared for path tests"
        );

        if (
            initialSave !=
            ConfigurationStorageResult::Success
        )
        {
            return;
        }

        const char* invalidPaths[] =
        {
            nullptr,
            "",
            "/",
            "config-test.json",
            "/directory/config.json",
            "/.",
            "/.."
        };

        for (const char* path : invalidPaths)
        {
            Serial.printf(
                "[STORAGE TEST] Invalid save path: %s\r\n",
                path != nullptr ? path : "(null)"
            );

            testRejectedSave(
                storage,
                registry,
                fixture,
                statistics,
                path,
                ConfigurationStorageResult::InvalidPath,
                false,
                "Invalid saving path rejected"
            );
        }
    }
    
    void testConfigurationDirectoryHandling(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        StorageTestFixture& fixture,
        TestStatistics& statistics)
    {
        constexpr char DirectoryPath[] =
            "/config-test-directory";

        const bool pathAvailable =
            !LittleFS.exists(DirectoryPath);

        check(
            statistics,
            pathAvailable,
            "Directory test path available"
        );

        if (!pathAvailable)
        {
            return;
        }

        const bool created =
            LittleFS.mkdir(DirectoryPath);

        check(
            statistics,
            created,
            "Configuration test directory created"
        );

        if (!created)
        {
            return;
        }

        testRejectedLoad(
            storage,
            registry,
            fixture,
            statistics,
            DirectoryPath,
            ConfigurationStorageResult::InvalidPath,
            false,
            "Directory rejected as load source"
        );

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        testRejectedSave(
            storage,
            registry,
            fixture,
            statistics,
            DirectoryPath,
            ConfigurationStorageResult::InvalidPath,
            false,
            "Directory rejected as save destination"
        );

        File directory = LittleFS.open(
            DirectoryPath,
            FILE_READ
        );

        check(
            statistics,
            directory && directory.isDirectory(),
            "Directory preserved after rejected operations"
        );

        directory.close();

        check(
            statistics,
            LittleFS.rmdir(DirectoryPath),
            "Configuration test directory removed"
        );

        check(
            statistics,
            !LittleFS.exists(DirectoryPath),
            "Configuration test directory no longer exists"
        );
    }    

    bool containsStorageValidationError(
        const ValidationResult& validation,
        ValidationErrorCode expectedCode,
        const char* expectedPath = nullptr)
    {
        for (
            size_t i = 0;
            i < validation.errorCount();
            ++i
        )
        {
            const ValidationError* error =
                validation.getError(i);

            if (error == nullptr)
            {
                continue;
            }

            if (error->code != expectedCode)
            {
                continue;
            }

            if (
                expectedPath == nullptr ||
                strcmp(error->path, expectedPath) == 0
            )
            {
                return true;
            }
        }

        return false;
    }    

    void testStorageValidationErrorPropagation(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        StorageTestFixture& fixture,
        TestStatistics& statistics)
    {
        // --------------------------------------------
        // Malformed JSON
        // --------------------------------------------

        constexpr char MalformedJson[] =
            "{\"schemaVersion\":";

        bool prepared = writeRawConfiguration(
            MalformedJson,
            sizeof(MalformedJson) - 1
        );

        check(
            statistics,
            prepared,
            "Malformed JSON prepared for error test"
        );

        if (prepared)
        {
            const auto result = storage.load(
                ConfigTestFilePath,
                fixture.destination,
                registry,
                fixture.validation
            );

            check(
                statistics,
                result ==
                    ConfigurationStorageResult::
                        DeserializationFailed,
                "Malformed JSON returns deserialization failure"
            );

            check(
                statistics,
                containsStorageValidationError(
                    fixture.validation,
                    ValidationErrorCode::InvalidJson
                ),
                "InvalidJson error propagated"
            );
        }

        // --------------------------------------------
        // Unsupported schema version
        // --------------------------------------------

        constexpr char UnsupportedSchema[] =
            "{\"schemaVersion\":65535}";

        prepared = writeRawConfiguration(
            UnsupportedSchema,
            sizeof(UnsupportedSchema) - 1
        );

        check(
            statistics,
            prepared,
            "Unsupported schema prepared for error test"
        );

        if (prepared)
        {
            const auto result = storage.load(
                ConfigTestFilePath,
                fixture.destination,
                registry,
                fixture.validation
            );

            check(
                statistics,
                result ==
                    ConfigurationStorageResult::
                        DeserializationFailed,
                "Unsupported schema returns deserialization failure"
            );

            check(
                statistics,
                containsStorageValidationError(
                    fixture.validation,
                    ValidationErrorCode::
                        UnsupportedSchemaVersion,
                    "schemaVersion"
                ),
                "Unsupported schema error and path propagated"
            );
        }

        // --------------------------------------------
        // Missing required property
        // --------------------------------------------

        constexpr char MissingProperty[] =
            "{\"schemaVersion\":1}";

        prepared = writeRawConfiguration(
            MissingProperty,
            sizeof(MissingProperty) - 1
        );

        check(
            statistics,
            prepared,
            "Missing property JSON prepared"
        );

        if (prepared)
        {
            const auto result = storage.load(
                ConfigTestFilePath,
                fixture.destination,
                registry,
                fixture.validation
            );

            check(
                statistics,
                result ==
                    ConfigurationStorageResult::
                        DeserializationFailed,
                "Missing property returns deserialization failure"
            );

            check(
                statistics,
                containsStorageValidationError(
                    fixture.validation,
                    ValidationErrorCode::MissingProperty,
                    "device"
                ),
                "Missing property error and path propagated"
            );
        }

        // --------------------------------------------
        // Unknown view reference during loading
        // --------------------------------------------

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        strcpy(
            fixture.source.display.sequence
                .entries[0].id,
            "unknown-view"
        );

        prepared = writeSerializedConfiguration(
            fixture.source
        );

        check(
            statistics,
            prepared,
            "Unknown reference configuration prepared"
        );

        if (prepared)
        {
            const auto result = storage.load(
                ConfigTestFilePath,
                fixture.destination,
                registry,
                fixture.validation
            );

            check(
                statistics,
                result ==
                    ConfigurationStorageResult::
                        ValidationFailed,
                "Unknown reference returns validation failure"
            );

            check(
                statistics,
                containsStorageValidationError(
                    fixture.validation,
                    ValidationErrorCode::UnknownReference
                ),
                "UnknownReference error propagated on load"
            );
        }

        // --------------------------------------------
        // Unknown view reference during saving
        // --------------------------------------------

        const auto saveResult = storage.save(
            ConfigTestFilePath,
            fixture.source,
            registry,
            fixture.validation
        );

        check(
            statistics,
            saveResult ==
                ConfigurationStorageResult::
                    ValidationFailed,
            "Unknown reference rejected during saving"
        );

        check(
            statistics,
            containsStorageValidationError(
                fixture.validation,
                ValidationErrorCode::UnknownReference
            ),
            "UnknownReference error propagated on save"
        );

        // --------------------------------------------
        // Reset validation errors
        // --------------------------------------------

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        const auto validSave = storage.save(
            ConfigTestFilePath,
            fixture.source,
            registry,
            fixture.validation
        );

        check(
            statistics,
            validSave ==
                ConfigurationStorageResult::Success,
            "Valid configuration saved after error tests"
        );

        check(
            statistics,
            fixture.validation.isValid() &&
            fixture.validation.errorCount() == 0 &&
            fixture.validation.totalErrorCount() == 0 &&
            !fixture.validation.isTruncated(),
            "All previous validation errors cleared"
        );
    }    

    void testRejectedConfigurationCreation(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        StorageTestFixture& fixture,
        TestStatistics& statistics)
    {
        const bool removed =
            removeIfExists(ConfigTestFilePath);

        check(
            statistics,
            removed,
            "Configuration file removed before creation test"
        );

        if (!removed)
        {
            return;
        }

        check(
            statistics,
            !LittleFS.exists(ConfigTestFilePath),
            "No configuration file exists"
        );

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        fixture.source.display.brightness
            .minimumLevel = 200;

        fixture.source.display.brightness
            .maximumLevel = 100;

        const auto semanticResult = storage.save(
            ConfigTestFilePath,
            fixture.source,
            registry,
            fixture.validation
        );

        check(
            statistics,
            semanticResult ==
                ConfigurationStorageResult::
                    ValidationFailed,
            "Invalid configuration creation rejected"
        );

        check(
            statistics,
            !fixture.validation.isValid(),
            "Creation failure contains validation errors"
        );

        check(
            statistics,
            !LittleFS.exists(ConfigTestFilePath),
            "Semantic failure does not create file"
        );

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        strcpy(
            fixture.source.display.sequence
                .entries[0].id,
            "unknown-view"
        );

        const auto referenceResult = storage.save(
            ConfigTestFilePath,
            fixture.source,
            registry,
            fixture.validation
        );

        check(
            statistics,
            referenceResult ==
                ConfigurationStorageResult::
                    ValidationFailed,
            "Invalid reference creation rejected"
        );

        check(
            statistics,
            containsStorageValidationError(
                fixture.validation,
                ValidationErrorCode::UnknownReference
            ),
            "Creation failure contains reference error"
        );

        check(
            statistics,
            !LittleFS.exists(ConfigTestFilePath),
            "Reference failure does not create file"
        );

        ConfigurationDefaults::apply(
            fixture.source,
            ConfigurationProfile::Production
        );

        const auto validResult = storage.save(
            ConfigTestFilePath,
            fixture.source,
            registry,
            fixture.validation
        );

        check(
            statistics,
            validResult ==
                ConfigurationStorageResult::Success,
            "Valid configuration creation succeeds"
        );

        check(
            statistics,
            LittleFS.exists(ConfigTestFilePath),
            "Valid configuration file created"
        );

        check(
            statistics,
            fixture.validation.isValid(),
            "Creation validation errors cleared"
        );
    }    

    void testConfigurationStorageBoundaries(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        TestStatistics& statistics)
    {
        Serial.println();

        Serial.println(
            "----------------------------------------"
        );

        Serial.println(
            "Configuration Storage Boundary Tests"
        );

        Serial.println(
            "----------------------------------------"
        );

        const bool pathAvailable =
            !LittleFS.exists(ConfigTestFilePath);

        check(
            statistics,
            pathAvailable,
            "Boundary test path available"
        );

        if (!pathAvailable)
        {
            return;
        }

        std::unique_ptr<StorageTestFixture> fixture(
            new (std::nothrow) StorageTestFixture{}
        );

        check(
            statistics,
            static_cast<bool>(fixture),
            "Boundary test fixture allocated"
        );

        if (!fixture)
        {
            return;
        }

        testMaximumConfigurationPersistence(
            storage,
            registry,
            *fixture,
            statistics
        );

        testConfigurationFileSizeBoundaries(
            storage,
            registry,
            *fixture,
            statistics
        );

        testInvalidConfigurationSavePaths(
            storage,
            registry,
            *fixture,
            statistics
        );

        testConfigurationDirectoryHandling(
            storage,
            registry,
            *fixture,
            statistics
        );

        testStorageValidationErrorPropagation(
            storage,
            registry,
            *fixture,
            statistics
        );

        testRejectedConfigurationCreation(
            storage,
            registry,
            *fixture,
            statistics
        );

        fixture.reset();

        check(
            statistics,
            removeIfExists(ConfigTestFilePath),
            "Boundary test configuration file removed"
        );
    }    

#if defined(ENABLE_STRESS_TESTS) && ENABLE_STRESS_TESTS

    constexpr uint32_t StorageStressIterations = 100;
    constexpr uint32_t StorageStressReportInterval = 10;

    constexpr char SafeStressPrimaryPath[] =
        "/config-stress-test.json";

    constexpr char SafeStressBackupPath[] =
        "/config-stress-test.backup.json";

    constexpr char SafeStressTemporaryPath[] =
        "/config-stress-test.tmp.json";    

    struct StorageStressStatistics
    {
        uint32_t completedIterations = 0;

        uint64_t totalSaveTimeMs = 0;
        uint64_t totalLoadTimeMs = 0;
        uint64_t totalTransactionTimeMs = 0;

        uint32_t maximumSaveTimeMs = 0;
        uint32_t maximumLoadTimeMs = 0;
        uint32_t maximumTransactionTimeMs = 0;

        uint32_t minimumObservedFreeHeap = UINT32_MAX;
        uint32_t minimumObservedLargestBlock = UINT32_MAX;
    };

    void updateStorageStressHeapStatistics(
        StorageStressStatistics& statistics)
    {
        const HeapSnapshot snapshot =
            captureHeapSnapshot();

        if (
            snapshot.freeBytes <
            statistics.minimumObservedFreeHeap
        )
        {
            statistics.minimumObservedFreeHeap =
                snapshot.freeBytes;
        }

        if (
            snapshot.largestFreeBlock <
            statistics.minimumObservedLargestBlock
        )
        {
            statistics.minimumObservedLargestBlock =
                snapshot.largestFreeBlock;
        }
    }

    bool executeStorageRoundTrip(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        StorageTestFixture& fixture,
        StorageStressStatistics& statistics)
    {
        updateStorageStressHeapStatistics(
            statistics
        );

        // --------------------------------------------
        // Save
        // --------------------------------------------

        const uint32_t saveStarted = millis();

        const auto saveResult = storage.save(
            ConfigTestFilePath,
            fixture.source,
            registry,
            fixture.validation
        );

        const uint32_t saveElapsed =
            millis() - saveStarted;

        statistics.totalSaveTimeMs += saveElapsed;

        if (
            saveElapsed >
            statistics.maximumSaveTimeMs
        )
        {
            statistics.maximumSaveTimeMs =
                saveElapsed;
        }

        if (
            saveResult !=
                ConfigurationStorageResult::Success ||
            !fixture.validation.isValid()
        )
        {
            Serial.printf(
                "[STRESS] Save failed: %u\r\n",
                static_cast<unsigned>(saveResult)
            );

            return false;
        }

        updateStorageStressHeapStatistics(
            statistics
        );

        // --------------------------------------------
        // Load
        // --------------------------------------------

        prepareLoadingDestination(fixture);

        const uint32_t loadStarted = millis();

        const auto loadResult = storage.load(
            ConfigTestFilePath,
            fixture.destination,
            registry,
            fixture.validation
        );

        const uint32_t loadElapsed =
            millis() - loadStarted;

        statistics.totalLoadTimeMs += loadElapsed;

        if (
            loadElapsed >
            statistics.maximumLoadTimeMs
        )
        {
            statistics.maximumLoadTimeMs =
                loadElapsed;
        }

        if (
            loadResult !=
                ConfigurationStorageResult::Success ||
            !fixture.validation.isValid()
        )
        {
            Serial.printf(
                "[STRESS] Load failed: %u\r\n",
                static_cast<unsigned>(loadResult)
            );

            return false;
        }

        updateStorageStressHeapStatistics(
            statistics
        );

        // --------------------------------------------
        // Verify canonical JSON equality
        // --------------------------------------------

        String expected;
        String actual;

        StringPrint expectedOutput(expected);
        StringPrint actualOutput(actual);

        if (!ConfigurationSerializer::serialize(
                fixture.source,
                expectedOutput,
                false))
        {
            Serial.println(
                "[STRESS] Source serialization failed"
            );

            return false;
        }

        if (!ConfigurationSerializer::serialize(
                fixture.destination,
                actualOutput,
                false))
        {
            Serial.println(
                "[STRESS] Destination serialization failed"
            );

            return false;
        }

        updateStorageStressHeapStatistics(
            statistics
        );

        if (expected != actual)
        {
            Serial.println(
                "[STRESS] Round-trip content mismatch"
            );

            return false;
        }

        ++statistics.completedIterations;

        return true;
    }

    void testRepeatedStorageOperations(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        TestStatistics& statistics)
    {
        Serial.println();

        Serial.println(
            "----------------------------------------"
        );

        Serial.println(
            "Configuration Storage Stress Tests"
        );

        Serial.println(
            "----------------------------------------"
        );

        // --------------------------------------------
        // Verify diagnostic path
        // --------------------------------------------

        const bool pathAvailable =
            !LittleFS.exists(ConfigTestFilePath);

        check(
            statistics,
            pathAvailable,
            "Stress test path available"
        );

        if (!pathAvailable)
        {
            return;
        }

        const HeapSnapshot heapBeforeFixture =
            captureHeapSnapshot();

        const size_t filesystemBefore =
            storage.getUsedBytes();

        printHeapSnapshot(
            "Before stress fixture",
            heapBeforeFixture
        );

        // --------------------------------------------
        // Allocate fixture
        // --------------------------------------------

        std::unique_ptr<StorageTestFixture> fixture(
            new (std::nothrow) StorageTestFixture{}
        );

        check(
            statistics,
            static_cast<bool>(fixture),
            "Stress test fixture allocated"
        );

        if (!fixture)
        {
            return;
        }

        // --------------------------------------------
        // Warm-up: default configuration
        // --------------------------------------------

        StorageStressStatistics warmupStatistics;

        ConfigurationDefaults::apply(
            fixture->source,
            ConfigurationProfile::Production
        );

        const bool defaultWarmup =
            executeStorageRoundTrip(
                storage,
                registry,
                *fixture,
                warmupStatistics
            );

        check(
            statistics,
            defaultWarmup,
            "Default configuration warm-up succeeds"
        );

        // --------------------------------------------
        // Warm-up: maximum configuration
        // --------------------------------------------

        applyMaximumStorageConfiguration(
            fixture->source
        );

        const bool maximumWarmup =
            executeStorageRoundTrip(
                storage,
                registry,
                *fixture,
                warmupStatistics
            );

        check(
            statistics,
            maximumWarmup,
            "Maximum configuration warm-up succeeds"
        );

        const HeapSnapshot heapBeforeIterations =
            captureHeapSnapshot();

        printHeapSnapshot(
            "Before stress iterations",
            heapBeforeIterations
        );

        // --------------------------------------------
        // Repeated save/load operations
        // --------------------------------------------

        StorageStressStatistics stressStatistics;

        bool allSucceeded =
            defaultWarmup && maximumWarmup;

        const uint32_t stressStarted = millis();

        if (allSucceeded)
        {
            for (
                uint32_t i = 0;
                i < StorageStressIterations;
                ++i
            )
            {
                if ((i % 2) == 0)
                {
                    ConfigurationDefaults::apply(
                        fixture->source,
                        ConfigurationProfile::Production
                    );
                }
                else
                {
                    applyMaximumStorageConfiguration(
                        fixture->source
                    );
                }

                if (!executeStorageRoundTrip(
                        storage,
                        registry,
                        *fixture,
                        stressStatistics))
                {
                    Serial.printf(
                        "[STRESS] Failed at iteration %u\r\n",
                        static_cast<unsigned>(i + 1)
                    );

                    allSucceeded = false;

                    break;
                }

                if (
                    ((i + 1) %
                        StorageStressReportInterval) == 0 ||
                    (i + 1) == StorageStressIterations
                )
                {
                    char description[48];

                    snprintf(
                        description,
                        sizeof(description),
                        "After iteration %u",
                        static_cast<unsigned>(i + 1)
                    );

                    printHeapSnapshot(
                        description,
                        captureHeapSnapshot()
                    );
                }

                // Allow other system tasks to execute.
                vTaskDelay(1);
            }
        }

        const uint32_t stressElapsed =
            millis() - stressStarted;

        check(
            statistics,
            allSucceeded &&
            stressStatistics.completedIterations ==
                StorageStressIterations,
            "All repeated storage round trips succeeded"
        );

        const HeapSnapshot heapAfterIterations =
            captureHeapSnapshot();

        printHeapSnapshot(
            "After stress iterations",
            heapAfterIterations
        );

        printHeapDifference(
            heapBeforeIterations,
            heapAfterIterations
        );

        // --------------------------------------------
        // Performance statistics
        // --------------------------------------------

        Serial.printf(
            "[STRESS] Completed iterations: %u/%u\r\n",
            static_cast<unsigned>(
                stressStatistics.completedIterations
            ),
            static_cast<unsigned>(
                StorageStressIterations
            )
        );

        Serial.printf(
            "[STRESS] Total elapsed: %u ms\r\n",
            static_cast<unsigned>(stressElapsed)
        );

        if (stressStatistics.completedIterations > 0)
        {
            const double averageSaveTime =
                static_cast<double>(
                    stressStatistics.totalSaveTimeMs
                ) /
                stressStatistics.completedIterations;

            const double averageLoadTime =
                static_cast<double>(
                    stressStatistics.totalLoadTimeMs
                ) /
                stressStatistics.completedIterations;

            Serial.printf(
                "[STRESS] Average save time: %.2f ms\r\n",
                averageSaveTime
            );

            Serial.printf(
                "[STRESS] Maximum save time: %u ms\r\n",
                static_cast<unsigned>(
                    stressStatistics.maximumSaveTimeMs
                )
            );

            Serial.printf(
                "[STRESS] Average load time: %.2f ms\r\n",
                averageLoadTime
            );

            Serial.printf(
                "[STRESS] Maximum load time: %u ms\r\n",
                static_cast<unsigned>(
                    stressStatistics.maximumLoadTimeMs
                )
            );

            Serial.printf(
                "[STRESS] Minimum sampled free heap: %u bytes\r\n",
                static_cast<unsigned>(
                    stressStatistics.minimumObservedFreeHeap
                )
            );

            Serial.printf(
                "[STRESS] Minimum sampled largest block: %u bytes\r\n",
                static_cast<unsigned>(
                    stressStatistics.minimumObservedLargestBlock
                )
            );
        }

        // --------------------------------------------
        // Cleanup
        // --------------------------------------------

        fixture.reset();

        const bool removed =
            removeIfExists(ConfigTestFilePath);

        check(
            statistics,
            removed,
            "Stress test configuration file removed"
        );

        check(
            statistics,
            !LittleFS.exists(ConfigTestFilePath),
            "No residual stress test file"
        );

        const size_t filesystemAfter =
            storage.getUsedBytes();

        check(
            statistics,
            filesystemAfter == filesystemBefore,
            "Filesystem allocation restored after stress test"
        );

        const HeapSnapshot heapAfterFixture =
            captureHeapSnapshot();

        printHeapSnapshot(
            "After stress fixture",
            heapAfterFixture
        );

        printHeapDifference(
            heapBeforeFixture,
            heapAfterFixture
        );

        Serial.printf(
            "[STRESS] Filesystem before: %u bytes\r\n",
            static_cast<unsigned>(filesystemBefore)
        );

        Serial.printf(
            "[STRESS] Filesystem after:  %u bytes\r\n",
            static_cast<unsigned>(filesystemAfter)
        );
    }

    void prepareSafeStressConfiguration(
        ApplicationConfig& configuration,
        uint32_t transactionId)
    {
        const bool maximumConfiguration =
            (transactionId % 2) != 0;

        if (maximumConfiguration)
        {
            applyMaximumStorageConfiguration(
                configuration
            );
        }
        else
        {
            ConfigurationDefaults::apply(
                configuration,
                ConfigurationProfile::Production
            );
        }

        char identifier[24];

        snprintf(
            identifier,
            sizeof(identifier),
            "Stress-%06lu",
            static_cast<unsigned long>(
                transactionId
            )
        );

        if (maximumConfiguration)
        {
            // Preserve the maximum-length device name.
            // Replace only its initial characters.

            memcpy(
                configuration.device.name,
                identifier,
                strlen(identifier)
            );
        }
        else
        {
            snprintf(
                configuration.device.name,
                sizeof(configuration.device.name),
                "%s",
                identifier
            );
        }
    }

    bool storageConfigurationsMatch(
        const ApplicationConfig& expected,
        const ApplicationConfig& actual)
    {
        String expectedJson;
        String actualJson;

        StringPrint expectedOutput(expectedJson);
        StringPrint actualOutput(actualJson);

        return
            ConfigurationSerializer::serialize(
                expected,
                expectedOutput,
                false
            ) &&
            ConfigurationSerializer::serialize(
                actual,
                actualOutput,
                false
            ) &&
            expectedJson == actualJson;
    }

    bool executeSafeStorageTransaction(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        StorageTestFixture& fixture,
        StorageStressStatistics& statistics,
        uint32_t transactionId)
    {
        using Result = ConfigurationStorageResult;

        const uint32_t transactionStarted =
            millis();

        updateStorageStressHeapStatistics(
            statistics
        );

        // ----------------------------------------
        // Prepare the next candidate
        // ----------------------------------------

        prepareSafeStressConfiguration(
            fixture.source,
            transactionId
        );

        // ----------------------------------------
        // Safe save
        // ----------------------------------------

        const uint32_t saveStarted = millis();

        const Result saveResult =
            storage.saveConfigurationForTest(
                SafeStressPrimaryPath,
                SafeStressBackupPath,
                SafeStressTemporaryPath,
                fixture.source,
                registry,
                fixture.validation
            );

        const uint32_t saveElapsed =
            millis() - saveStarted;

        if (
            saveResult != Result::Success ||
            !fixture.validation.isValid()
        )
        {
            Serial.printf(
                "[SAFE STRESS] Save failed: %u\r\n",
                static_cast<unsigned>(saveResult)
            );

            return false;
        }

        updateStorageStressHeapStatistics(
            statistics
        );

        // ----------------------------------------
        // Recover the committed configuration
        // ----------------------------------------

        prepareLoadingDestination(fixture);

        const uint32_t loadStarted = millis();

        const Result loadResult =
            storage.loadConfigurationForTest(
                SafeStressPrimaryPath,
                SafeStressBackupPath,
                fixture.destination,
                registry,
                fixture.validation
            );

        const uint32_t loadElapsed =
            millis() - loadStarted;

        if (
            loadResult != Result::Success ||
            !fixture.validation.isValid()
        )
        {
            Serial.printf(
                "[SAFE STRESS] Recovery failed: %u\r\n",
                static_cast<unsigned>(loadResult)
            );

            return false;
        }

        updateStorageStressHeapStatistics(
            statistics
        );

        if (!storageConfigurationsMatch(
                fixture.source,
                fixture.destination))
        {
            Serial.println(
                "[SAFE STRESS] Recovered configuration mismatch"
            );

            return false;
        }

        // ----------------------------------------
        // Verify the actual primary file
        // ----------------------------------------

        prepareLoadingDestination(fixture);

        const Result primaryResult =
            storage.load(
                SafeStressPrimaryPath,
                fixture.destination,
                registry,
                fixture.validation
            );

        if (
            primaryResult != Result::Success ||
            !fixture.validation.isValid() ||
            !storageConfigurationsMatch(
                fixture.source,
                fixture.destination
            )
        )
        {
            Serial.println(
                "[SAFE STRESS] Primary configuration mismatch"
            );

            return false;
        }

        // ----------------------------------------
        // Verify the previous committed version
        // ----------------------------------------

        if (transactionId == 0)
        {
            // The first successful save must not
            // create a backup.

            if (LittleFS.exists(SafeStressBackupPath))
            {
                Serial.println(
                    "[SAFE STRESS] Unexpected first backup"
                );

                return false;
            }
        }
        else
        {
            // Reconstruct the previous candidate.
            // No third ApplicationConfig is needed.

            prepareSafeStressConfiguration(
                fixture.source,
                transactionId - 1
            );

            prepareLoadingDestination(fixture);

            const Result backupResult =
                storage.load(
                    SafeStressBackupPath,
                    fixture.destination,
                    registry,
                    fixture.validation
                );

            if (
                backupResult != Result::Success ||
                !fixture.validation.isValid() ||
                !storageConfigurationsMatch(
                    fixture.source,
                    fixture.destination
                )
            )
            {
                Serial.println(
                    "[SAFE STRESS] Backup configuration mismatch"
                );

                return false;
            }
        }

        // ----------------------------------------
        // Verify transaction completion
        // ----------------------------------------

        if (LittleFS.exists(SafeStressTemporaryPath))
        {
            Serial.println(
                "[SAFE STRESS] Temporary file remains"
            );

            return false;
        }

        updateStorageStressHeapStatistics(
            statistics
        );

        const uint32_t transactionElapsed =
            millis() - transactionStarted;

        // Record timings only for fully successful
        // transactions.

        statistics.totalSaveTimeMs += saveElapsed;
        statistics.totalLoadTimeMs += loadElapsed;

        statistics.totalTransactionTimeMs +=
            transactionElapsed;

        if (
            saveElapsed >
            statistics.maximumSaveTimeMs
        )
        {
            statistics.maximumSaveTimeMs =
                saveElapsed;
        }

        if (
            loadElapsed >
            statistics.maximumLoadTimeMs
        )
        {
            statistics.maximumLoadTimeMs =
                loadElapsed;
        }

        if (
            transactionElapsed >
            statistics.maximumTransactionTimeMs
        )
        {
            statistics.maximumTransactionTimeMs =
                transactionElapsed;
        }

        ++statistics.completedIterations;

        return true;
    }

    void testRepeatedSafeStorageOperations(
        ConfigurationStorage& storage,
        const ViewRegistry& registry,
        TestStatistics& statistics)
    {
        Serial.println();

        Serial.println(
            "----------------------------------------"
        );

        Serial.println(
            "Safe Configuration Storage Stress Tests"
        );

        Serial.println(
            "----------------------------------------"
        );

        // ----------------------------------------
        // Verify isolated diagnostic paths
        // ----------------------------------------

        const bool pathsAvailable =
            !LittleFS.exists(SafeStressPrimaryPath) &&
            !LittleFS.exists(SafeStressBackupPath) &&
            !LittleFS.exists(SafeStressTemporaryPath);

        check(
            statistics,
            pathsAvailable,
            "Safe stress test paths available"
        );

        if (!pathsAvailable)
        {
            return;
        }

        const HeapSnapshot heapBeforeFixture =
            captureHeapSnapshot();

        const size_t filesystemBefore =
            storage.getUsedBytes();

        printHeapSnapshot(
            "Before safe stress fixture",
            heapBeforeFixture
        );

        // ----------------------------------------
        // Allocate existing fixture type
        // ----------------------------------------

        std::unique_ptr<StorageTestFixture> fixture(
            new (std::nothrow) StorageTestFixture{}
        );

        check(
            statistics,
            static_cast<bool>(fixture),
            "Safe stress test fixture allocated"
        );

        if (!fixture)
        {
            return;
        }

        // ----------------------------------------
        // Warm-up transactions
        // ----------------------------------------

        StorageStressStatistics warmupStatistics;

        const bool defaultWarmup =
            executeSafeStorageTransaction(
                storage,
                registry,
                *fixture,
                warmupStatistics,
                0
            );

        check(
            statistics,
            defaultWarmup,
            "Default safe-save warm-up succeeds"
        );

        const bool maximumWarmup =
            defaultWarmup &&
            executeSafeStorageTransaction(
                storage,
                registry,
                *fixture,
                warmupStatistics,
                1
            );

        check(
            statistics,
            maximumWarmup,
            "Maximum safe-save warm-up succeeds"
        );

        const HeapSnapshot heapBeforeIterations =
            captureHeapSnapshot();

        printHeapSnapshot(
            "Before safe stress iterations",
            heapBeforeIterations
        );

        // ----------------------------------------
        // Execute measured transactions
        // ----------------------------------------

        StorageStressStatistics stressStatistics;

        bool allSucceeded =
            defaultWarmup && maximumWarmup;

        const uint32_t stressStarted = millis();

        if (allSucceeded)
        {
            for (
                uint32_t i = 0;
                i < StorageStressIterations;
                ++i
            )
            {
                const uint32_t transactionId =
                    i + 2;

                if (!executeSafeStorageTransaction(
                        storage,
                        registry,
                        *fixture,
                        stressStatistics,
                        transactionId))
                {
                    Serial.printf(
                        "[SAFE STRESS] Failed at iteration %u\r\n",
                        static_cast<unsigned>(i + 1)
                    );

                    allSucceeded = false;

                    break;
                }

                if (
                    ((i + 1) %
                        StorageStressReportInterval) == 0 ||
                    (i + 1) == StorageStressIterations
                )
                {
                    char description[48];

                    snprintf(
                        description,
                        sizeof(description),
                        "After safe iteration %u",
                        static_cast<unsigned>(i + 1)
                    );

                    printHeapSnapshot(
                        description,
                        captureHeapSnapshot()
                    );
                }

                vTaskDelay(1);
            }
        }

        const uint32_t stressElapsed =
            millis() - stressStarted;

        check(
            statistics,
            allSucceeded &&
            stressStatistics.completedIterations ==
                StorageStressIterations,
            "All repeated safe-save transactions succeeded"
        );

        const HeapSnapshot heapAfterIterations =
            captureHeapSnapshot();

        printHeapSnapshot(
            "After safe stress iterations",
            heapAfterIterations
        );

        printHeapDifference(
            heapBeforeIterations,
            heapAfterIterations
        );

        // ----------------------------------------
        // Performance statistics
        // ----------------------------------------

        Serial.printf(
            "[SAFE STRESS] Completed iterations: %u/%u\r\n",
            static_cast<unsigned>(
                stressStatistics.completedIterations
            ),
            static_cast<unsigned>(
                StorageStressIterations
            )
        );

        Serial.printf(
            "[SAFE STRESS] Total elapsed: %u ms\r\n",
            static_cast<unsigned>(stressElapsed)
        );

        if (stressStatistics.completedIterations > 0)
        {
            const double count =
                static_cast<double>(
                    stressStatistics.completedIterations
                );

            Serial.printf(
                "[SAFE STRESS] Average safe-save time: %.2f ms\r\n",
                stressStatistics.totalSaveTimeMs / count
            );

            Serial.printf(
                "[SAFE STRESS] Maximum safe-save time: %u ms\r\n",
                static_cast<unsigned>(
                    stressStatistics.maximumSaveTimeMs
                )
            );

            Serial.printf(
                "[SAFE STRESS] Average recovery time: %.2f ms\r\n",
                stressStatistics.totalLoadTimeMs / count
            );

            Serial.printf(
                "[SAFE STRESS] Maximum recovery time: %u ms\r\n",
                static_cast<unsigned>(
                    stressStatistics.maximumLoadTimeMs
                )
            );

            Serial.printf(
                "[SAFE STRESS] Average transaction time: %.2f ms\r\n",
                stressStatistics.totalTransactionTimeMs /
                    count
            );

            Serial.printf(
                "[SAFE STRESS] Maximum transaction time: %u ms\r\n",
                static_cast<unsigned>(
                    stressStatistics.maximumTransactionTimeMs
                )
            );

            Serial.printf(
                "[SAFE STRESS] Minimum sampled free heap: %u bytes\r\n",
                static_cast<unsigned>(
                    stressStatistics.minimumObservedFreeHeap
                )
            );

            Serial.printf(
                "[SAFE STRESS] Minimum sampled largest block: %u bytes\r\n",
                static_cast<unsigned>(
                    stressStatistics.minimumObservedLargestBlock
                )
            );
        }

        // ----------------------------------------
        // Cleanup
        // ----------------------------------------

        fixture.reset();

        const bool primaryRemoved =
            removeIfExists(SafeStressPrimaryPath);

        const bool backupRemoved =
            removeIfExists(SafeStressBackupPath);

        const bool temporaryRemoved =
            removeIfExists(SafeStressTemporaryPath);

        check(
            statistics,
            primaryRemoved &&
            backupRemoved &&
            temporaryRemoved,
            "Safe stress test files removed"
        );

        check(
            statistics,
            !LittleFS.exists(SafeStressPrimaryPath) &&
            !LittleFS.exists(SafeStressBackupPath) &&
            !LittleFS.exists(SafeStressTemporaryPath),
            "No residual safe stress test files"
        );

        const size_t filesystemAfter =
            storage.getUsedBytes();

        check(
            statistics,
            filesystemAfter == filesystemBefore,
            "Filesystem allocation restored after safe stress test"
        );

        const HeapSnapshot heapAfterFixture =
            captureHeapSnapshot();

        printHeapSnapshot(
            "After safe stress fixture",
            heapAfterFixture
        );

        printHeapDifference(
            heapBeforeFixture,
            heapAfterFixture
        );

        Serial.printf(
            "[SAFE STRESS] Filesystem before: %u bytes\r\n",
            static_cast<unsigned>(filesystemBefore)
        );

        Serial.printf(
            "[SAFE STRESS] Filesystem after:  %u bytes\r\n",
            static_cast<unsigned>(filesystemAfter)
        );
    }


#endif

}

bool ConfigurationStorageTest::run(
    ConfigurationStorage& storage,
    const ViewRegistry& registry)
{
    Serial.println();
    Serial.println(
        "========================================"
    );
    Serial.println(
        "Configuration Storage Tests"
    );
    Serial.println(
        "========================================"
    );

    TestStatistics statistics;

    const HeapSnapshot heapBefore =
        captureHeapSnapshot();

    printHeapSnapshot(
        "Before storage suite",
        heapBefore
    );

    const size_t filesystemUsedBefore =
        storage.getUsedBytes();

    testUnavailableStorage(statistics);

    if (!storage.isAvailable())
    {
        Serial.println(
            "[STORAGE TEST] Filesystem unavailable"
        );

        Serial.println(
            "[STORAGE TEST] File operations skipped"
        );

        return false;
    }

    testStorageCapacity(
        storage,
        statistics
    );

    testFileOperations(statistics);

    testConfigurationLoading(
        storage,
        registry,
        statistics
    );    

    testConfigurationSaving(
        storage,
        registry,
        statistics
    );    

    testConfigurationStorageBoundaries(
        storage,
        registry,
        statistics
    );    

    check(
        statistics,
        ConfigurationStorage::testBoundedPrintBuffer(),
        "Bounded serialization buffer tests passed"
    );    

    check(
        statistics,
        storage.testTemporaryConfiguration(registry),
        "Temporary configuration tests passed"
    );    

    check(
        statistics,
        storage.testSafeConfigurationSave(registry),
        "Safe configuration save tests passed"
    );    

    check(
        statistics,
        storage.testConfigurationRecovery(registry),
        "Configuration recovery tests passed"
    );    

    check(
        statistics,
        storage.testUnsupportedSchemaProtection(registry),
        "Unsupported schema protection tests passed"
    );    

    check(
        statistics,
        storage.testConfigurationFailureScenarios(registry),
        "Configuration failure and interruption tests passed"
    );

#if defined(ENABLE_STRESS_TESTS) && ENABLE_STRESS_TESTS

    testRepeatedStorageOperations(
        storage,
        registry,
        statistics
    );

    testRepeatedSafeStorageOperations(
        storage,
        registry,
        statistics
    );    

#else

    Serial.println(
        "[STORAGE TEST] Extended stress tests skipped"
    );

#endif    

// Always attempt cleanup, even if a test
    // returned early after encountering an error.

    check(
        statistics,
        cleanTestFiles(),
        "Final test file cleanup succeeds"
    );

    const HeapSnapshot heapAfter =
        captureHeapSnapshot();

    printHeapSnapshot(
        "After storage suite",
        heapAfter
    );

    printHeapDifference(
        heapBefore,
        heapAfter
    );

    const size_t filesystemUsedAfter =
        storage.getUsedBytes();

    Serial.printf(
        "[STORAGE TEST] Filesystem before: %u bytes\r\n",
        static_cast<unsigned>(filesystemUsedBefore)
    );

    Serial.printf(
        "[STORAGE TEST] Filesystem after:  %u bytes\r\n",
        static_cast<unsigned>(filesystemUsedAfter)
    );

    Serial.printf(
        "[STORAGE TEST] Filesystem change: %+ld bytes\r\n",
        static_cast<long>(filesystemUsedAfter) -
        static_cast<long>(filesystemUsedBefore)
    );

    Serial.printf(
        "[STORAGE TEST] Filesystem used: %u bytes\r\n",
        static_cast<unsigned>(
            storage.getUsedBytes()
        )
    );

    Serial.println(
        "========================================"
    );

    Serial.printf(
        "Storage tests: %u passed, %u failed\r\n",
        statistics.passed,
        statistics.failed
    );

    Serial.println(
        "========================================"
    );

    return statistics.failed == 0;
}

#endif
