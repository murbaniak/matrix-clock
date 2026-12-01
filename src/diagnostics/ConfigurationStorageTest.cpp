#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS

#include "ConfigurationStorageTest.h"
#include "../config/ConfigurationStorage.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <string.h>

namespace
{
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
}

bool ConfigurationStorageTest::run(
    ConfigurationStorage& storage)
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

    const uint32_t heapBefore =
        ESP.getFreeHeap();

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

    // Always attempt cleanup, even if a test
    // returned early after encountering an error.

    check(
        statistics,
        cleanTestFiles(),
        "Final test file cleanup succeeds"
    );

    const uint32_t heapAfter =
        ESP.getFreeHeap();

    Serial.printf(
        "[STORAGE TEST] Heap before: %u bytes\r\n",
        static_cast<unsigned>(heapBefore)
    );

    Serial.printf(
        "[STORAGE TEST] Heap after:  %u bytes\r\n",
        static_cast<unsigned>(heapAfter)
    );

    Serial.printf(
        "[STORAGE TEST] Heap change: %+ld bytes\r\n",
        static_cast<long>(heapAfter) -
        static_cast<long>(heapBefore)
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
