#include "DiagnosticsConfig.h"

#include "CredentialStorageTest.h"

#if DIAGNOSTICS_LEVEL >= 1

#include "../config/CredentialStorage.h"
#include "../config/WiFiCredentials.h"

#include <Arduino.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <bootloader_random.h>

#include <string.h>

namespace
{
    using Result = CredentialStorageResult;

    constexpr char TestNamespace[] = "credentialsTest";
    constexpr char PasswordKey[] = "wifiCredentials";
    constexpr char SentinelKey[] = "sentinel";

    constexpr uint32_t SentinelValue = 0x12345678;

    struct TestStatistics
    {
        uint32_t passed = 0;
        uint32_t failed = 0;
    };

    struct HeapSnapshot
    {
        uint32_t freeBytes;
        uint32_t minimumFreeBytes;
        size_t largestFreeBlock;
    };

    // ------------------------------------------------------------
    // Diagnostic helpers
    // ------------------------------------------------------------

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

            Serial.printf(
                "[FAIL] %s\r\n",
                description
            );
        }
    }

    void printSection(const char* title)
    {
#if DIAGNOSTICS_LEVEL >= 2
        Serial.println();
        Serial.println(
            "----------------------------------------"
        );

        Serial.println(title);

        Serial.println(
            "----------------------------------------"
        );
#else
        (void)title;
#endif
    }

    HeapSnapshot captureHeap()
    {
        return
        {
            ESP.getFreeHeap(),
            ESP.getMinFreeHeap(),
            heap_caps_get_largest_free_block(
                MALLOC_CAP_8BIT
            )
        };
    }

    void printHeap(
        const char* description,
        const HeapSnapshot& snapshot)
    {
        Serial.printf(
            "[HEAP] %-24s Free: %lu, Min: %lu, Largest: %lu\r\n",
            description,
            static_cast<unsigned long>(
                snapshot.freeBytes
            ),
            static_cast<unsigned long>(
                snapshot.minimumFreeBytes
            ),
            static_cast<unsigned long>(
                snapshot.largestFreeBlock
            )
        );
    }

    void printHeapChange(
        const HeapSnapshot& before,
        const HeapSnapshot& after)
    {
        Serial.printf(
            "[HEAP] Free heap change: %+ld bytes\r\n",
            static_cast<long>(after.freeBytes) -
            static_cast<long>(before.freeBytes)
        );

        Serial.printf(
            "[HEAP] Largest block change: %+ld bytes\r\n",
            static_cast<long>(after.largestFreeBlock) -
            static_cast<long>(before.largestFreeBlock)
        );
    }

    bool testAdministratorCredentials(CredentialStorage& storage)
    {
        constexpr uint8_t password[] = "diagnostic-password";
        constexpr uint8_t wrongPassword[] = "wrong-password";
        const auto verifies = [&](const CredentialStorage& instance)
        {
            return instance.verifyAdministratorPassword(password, sizeof(password) - 1);
        };

        constexpr uint8_t defaultPassword[] = "admin";
        const auto defaults = [&](const CredentialStorage& instance)
        {
            bool usedDefault = false;
            return instance.verifyAdministratorPassword(defaultPassword, sizeof(defaultPassword) - 1,
                                                        &usedDefault) && usedDefault;
        };
        const bool absent = storage.clearAdministratorCredentials() == Result::Success &&
            defaults(storage) && !verifies(storage);
        bootloader_random_enable();
        const bool initialized = storage.setAdministratorPassword(password, sizeof(password) - 1);
        bootloader_random_disable();

        CredentialStorage reopened(CredentialStorage::DiagnosticNamespace::Test);
        const bool persisted = reopened.begin() && verifies(reopened) && !defaults(reopened) &&
            !reopened.verifyAdministratorPassword(wrongPassword, sizeof(wrongPassword) - 1);

        // SHA-256(bytes 0 through 15 || "diagnostic-password").
        uint8_t known[49] = {
            2, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
            0x27, 0xff, 0x4c, 0xd1, 0x58, 0xf8, 0x6d, 0xf6, 0xe1, 0x6c, 0x2b, 0x13,
            0x81, 0x33, 0xe1, 0x33, 0x24, 0xec, 0x81, 0xe2, 0x94, 0x02, 0xb9, 0x05,
            0x45, 0x6e, 0x98, 0xfe, 0x5e, 0xf6, 0x31, 0x83
        };
        Preferences preferences;
        const auto replaceRecord = [&]()
        {
            if (!preferences.begin(TestNamespace, false))
                return false;
            const bool written = preferences.putBytes("adminAlternate", known, sizeof(known)) == sizeof(known);
            preferences.end();
            return written;
        };
        const bool knownAnswer = replaceRecord() && verifies(reopened);
        known[0] = 1;
        const bool rejected = replaceRecord() && !verifies(reopened) && !defaults(reopened);
        const bool cleared = storage.clearAdministratorCredentials() == Result::Success;
        return absent && initialized && persisted && knownAnswer && rejected && cleared &&
            !verifies(reopened) && defaults(reopened);
    }

    // ------------------------------------------------------------
    // Credential helpers
    // ------------------------------------------------------------

    WiFiCredentials makeCredentials(
        const char* password)
    {
        WiFiCredentials credentials{};

        strcpy(credentials.ssid, "DiagnosticNetwork");

        const size_t length =
            strnlen(
                password,
                sizeof(credentials.password) - 1
            );

        memcpy(
            credentials.password,
            password,
            length
        );

        credentials.password[length] = '\0';

        return credentials;
    }

    WiFiCredentials makeCredentials(
        size_t length,
        char character)
    {
        WiFiCredentials credentials{};

        strcpy(credentials.ssid, "DiagnosticNetwork");

        const size_t maximumLength =
            sizeof(credentials.password) - 1;

        if (length > maximumLength)
        {
            length = maximumLength;
        }

        memset(
            credentials.password,
            character,
            length
        );

        credentials.password[length] = '\0';

        return credentials;
    }

    bool credentialsMatch(
        const WiFiCredentials& first,
        const WiFiCredentials& second)
    {
        return
            strncmp(
                first.ssid,
                second.ssid,
                sizeof(first.ssid)
            ) == 0 &&
            strncmp(
                first.password,
                second.password,
                sizeof(first.password)
            ) == 0;
    }

    void checkLoadFailure(
        CredentialStorage& storage,
        Result expectedResult,
        TestStatistics& statistics)
    {
        WiFiCredentials destination =
            makeCredentials("DestinationSentinel");

        const WiFiCredentials original =
            destination;

        const Result result =
            storage.loadWiFiCredentials(
                destination
            );

        check(
            statistics,
            result == expectedResult,
            "Load returns expected failure result"
        );

        check(
            statistics,
            credentialsMatch(destination, original),
            "Failed load preserves destination"
        );
    }

    void checkStoredCredentials(
        CredentialStorage& storage,
        const WiFiCredentials& expected,
        TestStatistics& statistics)
    {
        WiFiCredentials destination =
            makeCredentials("DestinationSentinel");

        const Result result =
            storage.loadWiFiCredentials(
                destination
            );

        check(
            statistics,
            result == Result::Success,
            "Stored credentials loaded successfully"
        );

        check(
            statistics,
            result == Result::Success &&
            credentialsMatch(destination, expected),
            "Loaded credentials match expected value"
        );
    }

    void checkRoundTrip(
        CredentialStorage& storage,
        const WiFiCredentials& credentials,
        TestStatistics& statistics)
    {
        const Result result =
            storage.saveWiFiCredentials(
                credentials
            );

        check(
            statistics,
            result == Result::Success,
            "Credentials saved successfully"
        );

        checkStoredCredentials(
            storage,
            credentials,
            statistics
        );
    }

    // ------------------------------------------------------------
    // Raw diagnostic NVS helpers
    //
    // These helpers access ONLY the reserved test namespace.
    // ------------------------------------------------------------

    bool removeTestKey(const char* key)
    {
        Preferences preferences;

        if (!preferences.begin(TestNamespace, false))
        {
            return false;
        }

        bool success = true;

        if (preferences.isKey(key))
        {
            success = preferences.remove(key);
        }

        if (success)
        {
            success = !preferences.isKey(key);
        }

        preferences.end();

        return success;
    }

    bool cleanupTestKeys()
    {
        const bool passwordRemoved =
            removeTestKey(PasswordKey);

        const bool sentinelRemoved =
            removeTestKey(SentinelKey);

        return passwordRemoved && sentinelRemoved;
    }

    bool testKeyExists(const char* key)
    {
        Preferences preferences;

        if (!preferences.begin(TestNamespace, true))
        {
            return false;
        }

        const bool exists =
            preferences.isKey(key);

        preferences.end();

        return exists;
    }

    bool writeRawBlob(
        const void* data,
        size_t length)
    {
        Preferences preferences;

        if (!preferences.begin(TestNamespace, false))
        {
            return false;
        }

        const size_t written =
            preferences.putBytes(
                PasswordKey,
                data,
                length
            );

        const bool success =
            written == length &&
            preferences.getType(PasswordKey) == PT_BLOB &&
            preferences.getBytesLength(PasswordKey) == length;

        preferences.end();

        return success;
    }
    bool writeRawInteger()
    {
        Preferences preferences;

        if (!preferences.begin(TestNamespace, false))
        {
            return false;
        }

        const size_t written =
            preferences.putUInt(
                PasswordKey,
                SentinelValue
            );

        const bool success =
            written == sizeof(uint32_t) &&
            preferences.getType(PasswordKey) == PT_U32 &&
            preferences.getUInt(PasswordKey, 0) ==
                SentinelValue;

        preferences.end();

        return success;
    }

    bool writeSentinel()
    {
        Preferences preferences;

        if (!preferences.begin(TestNamespace, false))
        {
            return false;
        }

        const size_t written =
            preferences.putUInt(
                SentinelKey,
                SentinelValue
            );

        preferences.end();

        return written == sizeof(uint32_t);
    }

    bool sentinelIsPreserved()
    {
        Preferences preferences;

        if (!preferences.begin(TestNamespace, true))
        {
            return false;
        }

        const bool preserved =
            preferences.getType(SentinelKey) == PT_U32 &&
            preferences.getUInt(SentinelKey, 0) ==
                SentinelValue;

        preferences.end();

        return preserved;
    }

    // ------------------------------------------------------------
    // Initialization and unavailable storage
    // ------------------------------------------------------------

    void testInitialization(
        CredentialStorage& storage,
        TestStatistics& statistics)
    {
        printSection(
            "Credential Storage Initialization Tests"
        );

        check(
            statistics,
            !storage.isAvailable(),
            "New credential storage is unavailable"
        );

        checkLoadFailure(
            storage,
            Result::StorageUnavailable,
            statistics
        );

        const WiFiCredentials credentials =
            makeCredentials("UnavailableTest");

        check(
            statistics,
            storage.saveWiFiCredentials(credentials) ==
                Result::StorageUnavailable,
            "Unavailable storage rejects saving"
        );

        check(
            statistics,
            storage.clearWiFiCredentials() ==
                Result::StorageUnavailable,
            "Unavailable storage rejects clearing"
        );

        check(
            statistics,
            storage.begin(),
            "Credential storage initialized"
        );

        check(
            statistics,
            storage.isAvailable(),
            "Credential storage reports availability"
        );

#if DIAGNOSTICS_LEVEL >= 2
        const HeapSnapshot before =
            captureHeap();

        bool repeatedInitializationSucceeded = true;

        for (uint8_t i = 0; i < 10; ++i)
        {
            if (!storage.begin())
            {
                repeatedInitializationSucceeded = false;
            }
        }

        const HeapSnapshot after =
            captureHeap();

        check(
            statistics,
            repeatedInitializationSucceeded,
            "Repeated initialization succeeds"
        );

        check(
            statistics,
            storage.isAvailable(),
            "Storage remains available"
        );

        printHeap(
            "Before repeated begin",
            before
        );

        printHeap(
            "After repeated begin",
            after
        );

        printHeapChange(before, after);
#endif
    }

    // ------------------------------------------------------------
    // Missing credentials
    // ------------------------------------------------------------

    void testMissingCredentials(
        CredentialStorage& storage,
        TestStatistics& statistics)
    {
        printSection(
            "Missing Credential Tests"
        );

        check(
            statistics,
            storage.clearWiFiCredentials() ==
                Result::Success,
            "Missing credential state prepared"
        );

        check(
            statistics,
            !testKeyExists(PasswordKey),
            "Password key does not exist"
        );

        checkLoadFailure(
            storage,
            Result::CredentialsNotFound,
            statistics
        );

        check(
            statistics,
            storage.clearWiFiCredentials() ==
                Result::Success,
            "Clearing missing credentials succeeds"
        );
    }

    // ------------------------------------------------------------
    // Standard credentials and boundary conditions
    // ------------------------------------------------------------

    void testCredentialRoundTrips(
        CredentialStorage& storage,
        TestStatistics& statistics)
    {
        printSection(
            "Credential Round-Trip Tests"
        );

        checkRoundTrip(
            storage,
            makeCredentials("DiagnosticPassword123"),
            statistics
        );

        checkRoundTrip(
            storage,
            makeCredentials(""),
            statistics
        );

        check(
            statistics,
            testKeyExists(PasswordKey),
            "Empty password is stored as an existing key"
        );

        checkRoundTrip(
            storage,
            makeCredentials(1, 'A'),
            statistics
        );

        checkRoundTrip(
            storage,
            makeCredentials(63, 'B'),
            statistics
        );

        checkRoundTrip(
            storage,
            makeCredentials(64, 'C'),
            statistics
        );

        checkRoundTrip(
            storage,
            makeCredentials("Short"),
            statistics
        );

        checkRoundTrip(
            storage,
            makeCredentials("Short"),
            statistics
        );

        checkRoundTrip(
            storage,
            makeCredentials(""),
            statistics
        );

        check(
            statistics,
            testKeyExists(PasswordKey),
            "Empty replacement preserves password key"
        );
    }

    // ------------------------------------------------------------
    // Invalid credential input
    // ------------------------------------------------------------

    void testInvalidCredentials(
        CredentialStorage& storage,
        TestStatistics& statistics)
    {
        printSection(
            "Invalid Credential Input Tests"
        );

        const WiFiCredentials validCredentials =
            makeCredentials("PreservedPassword");

        checkRoundTrip(
            storage,
            validCredentials,
            statistics
        );

        WiFiCredentials invalidCredentials =
            makeCredentials("ValidPassword");

        memset(
            invalidCredentials.password,
            'X',
            sizeof(invalidCredentials.password)
        );

        check(
            statistics,
            storage.saveWiFiCredentials(
                invalidCredentials
            ) == Result::InvalidCredentials,
            "Non-terminated password rejected"
        );

        checkStoredCredentials(
            storage,
            validCredentials,
            statistics
        );

        check(
            statistics,
            storage.clearWiFiCredentials() ==
                Result::Success,
            "Credentials removed before invalid creation test"
        );

        check(
            statistics,
            storage.saveWiFiCredentials(
                invalidCredentials
            ) == Result::InvalidCredentials,
            "Invalid credential creation rejected"
        );

        check(
            statistics,
            !testKeyExists(PasswordKey),
            "Rejected creation does not create password key"
        );

        checkLoadFailure(
            storage,
            Result::CredentialsNotFound,
            statistics
        );
    }

    // ------------------------------------------------------------
    // Invalid persisted values
    // ------------------------------------------------------------

    void testInvalidStoredCredentials(
        CredentialStorage& storage,
        TestStatistics& statistics)
    {
        printSection(
            "Invalid Stored Credential Tests"
        );

        uint8_t oversizedRecord[
            sizeof(WiFiCredentials) + 1
        ]{};

        check(
            statistics,
            removeTestKey(PasswordKey),
            "Credential key cleared before oversized test"
        );

        check(
            statistics,
            writeRawBlob(
                oversizedRecord,
                sizeof(oversizedRecord)
            ),
            "Oversized credential record prepared"
        );

        checkLoadFailure(
            storage,
            Result::InvalidCredentials,
            statistics
        );

        check(
            statistics,
            testKeyExists(PasswordKey),
            "Rejected load preserves stored credential key"
        );

        checkRoundTrip(
            storage,
            makeCredentials("RecoveredPassword"),
            statistics
        );

        check(
            statistics,
            removeTestKey(PasswordKey),
            "Credential key cleared before wrong-type test"
        );

        check(
            statistics,
            writeRawInteger(),
            "Incorrect NVS value type prepared"
        );

        checkLoadFailure(
            storage,
            Result::InvalidCredentials,
            statistics
        );

        check(
            statistics,
            testKeyExists(PasswordKey),
            "Rejected wrong-type load preserves key"
        );

        check(
            statistics,
            storage.clearWiFiCredentials() ==
                Result::Success,
            "Wrong-type credential key removed"
        );

        check(
            statistics,
            !testKeyExists(PasswordKey),
            "Wrong-type credential key no longer exists"
        );

        checkRoundTrip(
            storage,
            makeCredentials("ValidAfterInvalidType"),
            statistics
        );
    }
    // ------------------------------------------------------------
    // Persistence across independently initialized instances
    // ------------------------------------------------------------

    void testPersistence(
        CredentialStorage& storage,
        TestStatistics& statistics)
    {
        printSection(
            "Credential Persistence Tests"
        );

        const WiFiCredentials expected =
            makeCredentials("PersistentPassword");

        checkRoundTrip(
            storage,
            expected,
            statistics
        );

        CredentialStorage reopenedStorage(
            CredentialStorage::DiagnosticNamespace::Test
        );

        check(
            statistics,
            !reopenedStorage.isAvailable(),
            "Independent storage initially unavailable"
        );

        check(
            statistics,
            reopenedStorage.begin(),
            "Independent storage initialized"
        );

        check(
            statistics,
            reopenedStorage.isAvailable(),
            "Independent storage available"
        );

        checkStoredCredentials(
            reopenedStorage,
            expected,
            statistics
        );

        const WiFiCredentials replacement =
            makeCredentials(64, 'P');

        checkRoundTrip(
            reopenedStorage,
            replacement,
            statistics
        );

        checkStoredCredentials(
            storage,
            replacement,
            statistics
        );

        check(
            statistics,
            reopenedStorage.clearWiFiCredentials() ==
                Result::Success,
            "Credentials cleared through independent instance"
        );

        checkLoadFailure(
            storage,
            Result::CredentialsNotFound,
            statistics
        );
    }

    // ------------------------------------------------------------
    // Key-specific removal
    // ------------------------------------------------------------

    void testCredentialRemoval(
        CredentialStorage& storage,
        TestStatistics& statistics)
    {
        printSection(
            "Credential Removal Tests"
        );

        check(
            statistics,
            writeSentinel(),
            "Unrelated sentinel key created"
        );

        check(
            statistics,
            sentinelIsPreserved(),
            "Sentinel key contains expected value"
        );

        checkRoundTrip(
            storage,
            makeCredentials("PasswordToRemove"),
            statistics
        );

        check(
            statistics,
            sentinelIsPreserved(),
            "Saving credentials preserves unrelated key"
        );

        check(
            statistics,
            storage.clearWiFiCredentials() ==
                Result::Success,
            "Existing credentials cleared"
        );

        check(
            statistics,
            !testKeyExists(PasswordKey),
            "Password key removed"
        );

        checkLoadFailure(
            storage,
            Result::CredentialsNotFound,
            statistics
        );

        check(
            statistics,
            sentinelIsPreserved(),
            "Clearing credentials preserves unrelated key"
        );

        check(
            statistics,
            storage.clearWiFiCredentials() ==
                Result::Success,
            "Repeated credential clearing succeeds"
        );

        check(
            statistics,
            sentinelIsPreserved(),
            "Repeated clearing preserves unrelated key"
        );

        check(statistics, writeRawInteger() &&
                          storage.clearWiFiCredentials() == Result::Success &&
                          !testKeyExists(PasswordKey) && sentinelIsPreserved(),
              "Credential clearing removes an invalid typed key and preserves unrelated data");

        check(
            statistics,
            removeTestKey(SentinelKey),
            "Sentinel key removed"
        );

        check(
            statistics,
            !testKeyExists(SentinelKey),
            "Sentinel key no longer exists"
        );
    }

    // ------------------------------------------------------------
    // Lightweight repeated-operation heap check
    // ------------------------------------------------------------

    void testRepeatedOperations(
        CredentialStorage& storage,
        TestStatistics& statistics)
    {
        printSection(
            "Repeated Credential Operation Tests"
        );

        constexpr uint8_t IterationCount = 10;

        // Warm up the NVS operation paths before measurement.
        checkRoundTrip(
            storage,
            makeCredentials(64, 'W'),
            statistics
        );

        check(
            statistics,
            storage.clearWiFiCredentials() ==
                Result::Success,
            "Credential operation warm-up completed"
        );

        const HeapSnapshot before =
            captureHeap();

        size_t minimumSampledFreeHeap =
            before.freeBytes;

        size_t minimumSampledLargestBlock =
            before.largestFreeBlock;

        uint8_t completedIterations = 0;

        const uint32_t startTime = millis();

        for (uint8_t i = 0; i < IterationCount; ++i)
        {
            const WiFiCredentials expected =
                (i % 2 == 0)
                    ? makeCredentials("")
                    : makeCredentials(64, 'R');

            if (storage.saveWiFiCredentials(expected) !=
                Result::Success)
            {
                break;
            }

            WiFiCredentials restored{};

            if (storage.loadWiFiCredentials(restored) !=
                Result::Success)
            {
                break;
            }

            if (!credentialsMatch(restored, expected))
            {
                break;
            }

            if (storage.clearWiFiCredentials() !=
                Result::Success)
            {
                break;
            }

            if (storage.loadWiFiCredentials(restored) !=
                Result::CredentialsNotFound)
            {
                break;
            }

            ++completedIterations;

            const HeapSnapshot current =
                captureHeap();

            if (current.freeBytes <
                minimumSampledFreeHeap)
            {
                minimumSampledFreeHeap =
                    current.freeBytes;
            }

            if (current.largestFreeBlock <
                minimumSampledLargestBlock)
            {
                minimumSampledLargestBlock =
                    current.largestFreeBlock;
            }

            yield();
        }

        const uint32_t elapsedTime =
            millis() - startTime;

        const HeapSnapshot after =
            captureHeap();

        check(
            statistics,
            completedIterations == IterationCount,
            "All repeated credential operations succeeded"
        );

        check(
            statistics,
            !testKeyExists(PasswordKey),
            "Repeated operations leave no password key"
        );

        Serial.printf(
            "[CREDENTIAL TEST] Iterations: %u/%u\r\n",
            static_cast<unsigned int>(
                completedIterations
            ),
            static_cast<unsigned int>(
                IterationCount
            )
        );

        Serial.printf(
            "[CREDENTIAL TEST] Elapsed: %lu ms\r\n",
            static_cast<unsigned long>(
                elapsedTime
            )
        );

        Serial.printf(
            "[HEAP] Minimum sampled free: %lu bytes\r\n",
            static_cast<unsigned long>(
                minimumSampledFreeHeap
            )
        );

        Serial.printf(
            "[HEAP] Minimum sampled largest: %lu bytes\r\n",
            static_cast<unsigned long>(
                minimumSampledLargestBlock
            )
        );

        printHeap(
            "Before repeated operations",
            before
        );

        printHeap(
            "After repeated operations",
            after
        );

        printHeapChange(before, after);
    }

    void testSsidAssociation(
        CredentialStorage& storage,
        TestStatistics& statistics)
    {
        printSection("Credential SSID Association Tests");

        WiFiCredentials first =
            makeCredentials("PasswordA");

        strcpy(first.ssid, "NetworkA");

        checkRoundTrip(storage, first, statistics);

        WiFiCredentials second =
            makeCredentials("PasswordB");

        strcpy(second.ssid, "NetworkB");

        checkRoundTrip(storage, second, statistics);

        WiFiCredentials invalid = second;
        invalid.ssid[0] = '\0';

        check(
            statistics,
            storage.saveWiFiCredentials(invalid) ==
                Result::InvalidCredentials,
            "Empty SSID rejected"
        );

        memset(
            invalid.ssid,
            'X',
            sizeof(invalid.ssid)
        );

        check(
            statistics,
            storage.saveWiFiCredentials(invalid) ==
                Result::InvalidCredentials,
            "Non-terminated SSID rejected"
        );

        checkStoredCredentials(
            storage,
            second,
            statistics
        );

        WiFiCredentials maximum = second;

        memset(
            maximum.ssid,
            'S',
            sizeof(maximum.ssid) - 1
        );

        maximum.ssid[
            sizeof(maximum.ssid) - 1
        ] = '\0';

        checkRoundTrip(
            storage,
            maximum,
            statistics
        );
    }

}

// ================================================================
// Public diagnostic entry point
// ================================================================

Diagnostics::Result CredentialStorageTest::run()
{
    TestStatistics statistics{};

#if DIAGNOSTICS_LEVEL >= 2
    const HeapSnapshot before =
        captureHeap();

    printHeap(
        "Before credential suite",
        before
    );

#endif

    CredentialStorage storage(
        CredentialStorage::DiagnosticNamespace::Test
    );

    testInitialization(
        storage,
        statistics
    );

    if (!storage.isAvailable())
    {
        return Diagnostics::Result::Incomplete;
    }

    {
        const bool initialCleanupSucceeded =
            cleanupTestKeys();

        check(
            statistics,
            initialCleanupSucceeded,
            "Previous diagnostic keys removed"
        );

        if (initialCleanupSucceeded)
        {
            check(statistics, testAdministratorCredentials(storage),
                  "Administrator verifier persists, rejects malformed records and can be erased");

            testMissingCredentials(
                storage,
                statistics
            );

            testCredentialRoundTrips(
                storage,
                statistics
            );

#if DIAGNOSTICS_LEVEL >= 2
            testSsidAssociation(
                storage,
                statistics
            );            

#endif

            testInvalidCredentials(
                storage,
                statistics
            );

#if DIAGNOSTICS_LEVEL >= 2
            testInvalidStoredCredentials(
                storage,
                statistics
            );

            testPersistence(
                storage,
                statistics
            );

#endif

            testCredentialRemoval(
                storage,
                statistics
            );

#if DIAGNOSTICS_LEVEL >= 2
            testRepeatedOperations(
                storage,
                statistics
            );
#endif

        }

        printSection(
            "Credential Test Cleanup"
        );

        check(
            statistics,
            cleanupTestKeys(),
            "Final diagnostic key cleanup succeeds"
        );

        check(
            statistics,
            !testKeyExists(PasswordKey),
            "No residual diagnostic password key"
        );

        check(
            statistics,
            !testKeyExists(SentinelKey),
            "No residual diagnostic sentinel key"
        );
    }
#if DIAGNOSTICS_LEVEL >= 2
    const HeapSnapshot after = captureHeap();
    printHeap("After credential suite", after);
    printHeapChange(before, after);
#endif

    return statistics.failed == 0 ? Diagnostics::Result::Passed : Diagnostics::Result::Failed;
}

#endif
