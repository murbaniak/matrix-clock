#include "ConfigurationManagerTest.h"

#if defined(ENABLE_DIAGNOSTICS) && ENABLE_DIAGNOSTICS

#include "../config/ConfigurationManager.h"
#include "../config/ConfigurationStorage.h"
#include "../config/CredentialStorage.h"

#include <Arduino.h>
#include <LittleFS.h>

#include <cstring>
#include <memory>
#include <new>

namespace
{
    using UpdateResult = ConfigurationUpdateResult;
    using CredentialResult = CredentialStorageResult;

    struct TestStatistics
    {
        uint32_t passed = 0;
        uint32_t failed = 0;
    };

    struct TestFixture
    {
        ApplicationConfig config{};
        ApplicationConfig snapshot{};
        ValidationResult validation{};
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

            Serial.printf(
                "[FAIL] %s\r\n",
                description
            );
        }
    }

    bool configurationFilesExist()
    {
        return
            LittleFS.exists("/config.json") ||
            LittleFS.exists("/config.backup.json") ||
            LittleFS.exists("/config.tmp.json");
    }

    bool removeConfigurationFiles()
    {
        const char* paths[] =
        {
            "/config.json",
            "/config.backup.json",
            "/config.tmp.json"
        };

        bool success = true;

        for (const char* path : paths)
        {
            if (LittleFS.exists(path))
            {
                if (!LittleFS.remove(path))
                {
                    success = false;
                }
            }
        }

        return success &&
               !configurationFilesExist();
    }

    WiFiCredentials makeCredentials(
        const char* ssid,
        const char* password)
    {
        WiFiCredentials credentials{};

        snprintf(
            credentials.ssid,
            sizeof(credentials.ssid),
            "%s",
            ssid
        );

        snprintf(
            credentials.password,
            sizeof(credentials.password),
            "%s",
            password
        );

        return credentials;
    }

    bool credentialsMatch(
        const WiFiCredentials& first,
        const WiFiCredentials& second)
    {
        return
            std::strcmp(
                first.ssid,
                second.ssid
            ) == 0 &&
            std::strcmp(
                first.password,
                second.password
            ) == 0;
    }

    void runIntegrationTests(
        ConfigurationStorage& storage,
        CredentialStorage& credentialStorage,
        const ViewRegistry& registry,
        TestFixture& fixture,
        TestStatistics& statistics)
    {
        // ------------------------------------------------
        // 1. First boot and persistent configuration
        // ------------------------------------------------

        std::unique_ptr<ConfigurationManager> manager(
            new (std::nothrow) ConfigurationManager(
                storage,
                credentialStorage
            )
        );

        check(
            statistics,
            manager != nullptr,
            "Manager allocation"
        );

        if (!manager)
        {
            return;
        }

        const bool initialized =
            manager->begin(
                ConfigurationProfile::Wokwi,
                registry,
                fixture.validation
            );

        check(
            statistics,
            initialized,
            "First manager initialization"
        );

        if (!initialized)
        {
            return;
        }

        check(
            statistics,
            manager->getRevision() == 1,
            "Initial revision is 1"
        );

        check(
            statistics,
            LittleFS.exists("/config.json"),
            "Default configuration persisted"
        );

        uint32_t revision = 0;

        const bool snapshotRetrieved =
            manager->getSnapshot(
                fixture.config,
                revision
            );

        check(
            statistics,
            snapshotRetrieved,
            "Initial configuration snapshot retrieved"
        );

        if (!snapshotRetrieved)
        {
            return;
        }

        check(
            statistics,
            !manager->hasWiFiCredentials(),
            "No credentials initially available"
        );

        // ------------------------------------------------
        // 2. Reopen persisted configuration
        // ------------------------------------------------

        manager.reset(
            new (std::nothrow) ConfigurationManager(
                storage,
                credentialStorage
            )
        );

        check(
            statistics,
            manager != nullptr,
            "Second manager allocation"
        );

        if (!manager)
        {
            return;
        }

        // Use Production defaults deliberately.
        // Persisted Wokwi configuration must take priority.

        const bool reopened =
            manager->begin(
                ConfigurationProfile::Production,
                registry,
                fixture.validation
            );

        check(
            statistics,
            reopened,
            "Second manager initialization"
        );

        if (!reopened)
        {
            return;
        }

        check(
            statistics,
            manager->getSnapshot(
                fixture.snapshot,
                revision
            ),
            "Persisted snapshot retrieved"
        );

        check(
            statistics,
            fixture.snapshot.services.wifi.enabled &&
            std::strcmp(
                fixture.snapshot.services.wifi.ssid,
                "Wokwi-GUEST"
            ) == 0,
            "Persisted configuration overrides profile defaults"
        );

        // ------------------------------------------------
        // 3. Replace application configuration
        // ------------------------------------------------

        fixture.config = fixture.snapshot;

        strcpy(
            fixture.config.device.name,
            "Integration Test Clock"
        );

        strcpy(
            fixture.config.services.wifi.ssid,
            "IntegrationNetworkA"
        );

        const uint32_t previousRevision =
            manager->getRevision();

        const auto replaceResult =
            manager->replaceConfiguration(
                fixture.config,
                previousRevision,
                registry,
                fixture.validation
            );

        check(
            statistics,
            replaceResult == UpdateResult::Success,
            "Application configuration replaced"
        );

        if (replaceResult != UpdateResult::Success)
        {
            return;
        }

        check(
            statistics,
            manager->getRevision() ==
                previousRevision + 1,
            "Configuration replacement increments revision"
        );

        check(
            statistics,
            manager->getSnapshot(
                fixture.snapshot,
                revision
            ) &&
            std::strcmp(
                fixture.snapshot.device.name,
                "Integration Test Clock"
            ) == 0,
            "Updated configuration active"
        );

        check(
            statistics,
            LittleFS.exists("/config.backup.json"),
            "Previous configuration backed up"
        );

        // ------------------------------------------------
        // 4. Reject stale configuration revision
        // ------------------------------------------------

        const uint32_t currentRevision =
            manager->getRevision();

        check(
            statistics,
            manager->replaceConfiguration(
                fixture.config,
                previousRevision,
                registry,
                fixture.validation
            ) == UpdateResult::RevisionConflict,
            "Stale configuration revision rejected"
        );

        check(
            statistics,
            manager->getRevision() == currentRevision,
            "Rejected replacement preserves revision"
        );

        // ------------------------------------------------
        // 5. Save matching credentials
        // ------------------------------------------------

        const WiFiCredentials credentials =
            makeCredentials(
                "IntegrationNetworkA",
                "DiagnosticPassword"
            );

        const uint32_t credentialRevision =
            manager->getRevision();

        const auto credentialResult =
            manager->replaceWiFiCredentials(
                credentials,
                credentialRevision
            );

        check(
            statistics,
            credentialResult == UpdateResult::Success,
            "Matching credentials accepted"
        );

        if (credentialResult != UpdateResult::Success)
        {
            return;
        }

        check(
            statistics,
            manager->hasWiFiCredentials(),
            "Matching credentials available"
        );

        check(
            statistics,
            manager->getRevision() ==
                credentialRevision + 1,
            "Credential replacement increments revision"
        );

        WiFiCredentials restored{};

        check(
            statistics,
            manager->getWiFiCredentials(restored) &&
            credentialsMatch(restored, credentials),
            "Active credentials match saved credentials"
        );

        check(
            statistics,
            credentialStorage.loadWiFiCredentials(
                restored
            ) == CredentialResult::Success &&
            credentialsMatch(restored, credentials),
            "Credentials persisted in NVS"
        );

        // ------------------------------------------------
        // 6. Reject credentials for a different SSID
        // ------------------------------------------------

        const WiFiCredentials mismatched =
            makeCredentials(
                "IntegrationNetworkB",
                "DifferentPassword"
            );

        const uint32_t beforeRejection =
            manager->getRevision();

        check(
            statistics,
            manager->replaceWiFiCredentials(
                mismatched,
                beforeRejection
            ) == UpdateResult::InvalidCredentials,
            "Mismatched credentials rejected"
        );

        check(
            statistics,
            manager->getRevision() == beforeRejection,
            "Rejected credentials preserve revision"
        );

        check(
            statistics,
            manager->getWiFiCredentials(restored) &&
            credentialsMatch(restored, credentials),
            "Rejected credentials preserve active credentials"
        );

        check(
            statistics,
            credentialStorage.loadWiFiCredentials(
                restored
            ) == CredentialResult::Success &&
            credentialsMatch(restored, credentials),
            "Rejected credentials preserve persisted credentials"
        );

        check(
            statistics,
            manager->replaceWiFiCredentials(
                credentials,
                credentialRevision
            ) == UpdateResult::RevisionConflict,
            "Stale credential revision rejected"
        );

        // ------------------------------------------------
        // 7. Reopen configuration and credentials
        // ------------------------------------------------

        manager.reset(
            new (std::nothrow) ConfigurationManager(
                storage,
                credentialStorage
            )
        );

        check(
            statistics,
            manager != nullptr,
            "Third manager allocation"
        );

        if (!manager)
        {
            return;
        }

        const bool restoredManager =
            manager->begin(
                ConfigurationProfile::Production,
                registry,
                fixture.validation
            );

        check(
            statistics,
            restoredManager,
            "Manager reopened after modifications"
        );

        if (!restoredManager)
        {
            return;
        }

        check(
            statistics,
            manager->getSnapshot(
                fixture.snapshot,
                revision
            ) &&
            std::strcmp(
                fixture.snapshot.device.name,
                "Integration Test Clock"
            ) == 0 &&
            std::strcmp(
                fixture.snapshot.services.wifi.ssid,
                "IntegrationNetworkA"
            ) == 0,
            "Modified configuration restored"
        );

        check(
            statistics,
            manager->hasWiFiCredentials() &&
            manager->getWiFiCredentials(restored) &&
            credentialsMatch(restored, credentials),
            "Matching persisted credentials restored"
        );

        // ------------------------------------------------
        // 8. Change configured SSID
        // ------------------------------------------------

        fixture.config = fixture.snapshot;

        strcpy(
            fixture.config.services.wifi.ssid,
            "IntegrationNetworkB"
        );

        const auto ssidChangeResult =
            manager->replaceConfiguration(
                fixture.config,
                manager->getRevision(),
                registry,
                fixture.validation
            );

        check(
            statistics,
            ssidChangeResult == UpdateResult::Success,
            "Configured SSID changed"
        );

        if (ssidChangeResult != UpdateResult::Success)
        {
            return;
        }

        check(
            statistics,
            !manager->hasWiFiCredentials(),
            "Previous credentials unavailable after SSID change"
        );

        check(
            statistics,
            manager->getWiFiCredentials(restored) &&
            restored.password[0] == '\0',
            "Previous password removed from active snapshot"
        );

        check(
            statistics,
            credentialStorage.loadWiFiCredentials(
                restored
            ) == CredentialResult::Success &&
            credentialsMatch(restored, credentials),
            "SSID change preserves unrelated NVS record"
        );

        // ------------------------------------------------
        // 9. Verify mismatch after reopening
        // ------------------------------------------------

        manager.reset(
            new (std::nothrow) ConfigurationManager(
                storage,
                credentialStorage
            )
        );

        check(
            statistics,
            manager != nullptr,
            "Fourth manager allocation"
        );

        if (!manager)
        {
            return;
        }

        const bool mismatchReopened =
            manager->begin(
                ConfigurationProfile::Production,
                registry,
                fixture.validation
            );

        check(
            statistics,
            mismatchReopened,
            "Manager reopened with mismatched credentials"
        );

        if (!mismatchReopened)
        {
            return;
        }

        check(
            statistics,
            !manager->hasWiFiCredentials(),
            "Mismatched credentials rejected during startup"
        );

        // ------------------------------------------------
        // 10. Explicitly configured open network
        // ------------------------------------------------

        const WiFiCredentials openCredentials =
            makeCredentials(
                "IntegrationNetworkB",
                ""
            );

        check(
            statistics,
            manager->replaceWiFiCredentials(
                openCredentials,
                manager->getRevision()
            ) == UpdateResult::Success,
            "Explicit empty password accepted"
        );

        check(
            statistics,
            manager->hasWiFiCredentials(),
            "Empty password distinguished from missing credentials"
        );

        check(
            statistics,
            manager->getWiFiCredentials(restored) &&
            credentialsMatch(restored, openCredentials),
            "Open-network credentials active"
        );

        check(
            statistics,
            credentialStorage.loadWiFiCredentials(
                restored
            ) == CredentialResult::Success &&
            credentialsMatch(restored, openCredentials),
            "Open-network credentials persisted"
        );

        // ------------------------------------------------
        // 11. Clear credentials
        // ------------------------------------------------

        const uint32_t beforeClear =
            manager->getRevision();

        check(
            statistics,
            manager->clearWiFiCredentials(
                beforeClear
            ) == UpdateResult::Success,
            "Credentials cleared"
        );

        check(
            statistics,
            manager->getRevision() == beforeClear + 1,
            "Credential removal increments revision"
        );

        check(
            statistics,
            !manager->hasWiFiCredentials(),
            "Active credentials unavailable after clearing"
        );

        check(
            statistics,
            credentialStorage.loadWiFiCredentials(
                restored
            ) == CredentialResult::CredentialsNotFound,
            "Persisted credentials removed"
        );

        check(
            statistics,
            manager->clearWiFiCredentials(
                beforeClear
            ) == UpdateResult::RevisionConflict,
            "Stale credential removal rejected"
        );
    }
}

bool ConfigurationManagerTest::run(
    ConfigurationStorage& storage,
    const ViewRegistry& registry)
{
#ifndef WOKWI_SIMULATION

    Serial.println(
        "[CONFIG TEST] Skipped: Wokwi only"
    );

    return true;

#else

    Serial.println();
    Serial.println(
        "========================================"
    );
    Serial.println(
        "ConfigurationManager Integration Tests"
    );
    Serial.println(
        "========================================"
    );

    if (!storage.isAvailable())
    {
        Serial.println(
            "[CONFIG TEST] Storage unavailable"
        );

        return false;
    }

    // Never overwrite an existing configuration.

    if (configurationFilesExist())
    {
        Serial.println(
            "[CONFIG TEST] Skipped: existing configuration files"
        );

        return false;
    }

    CredentialStorage credentialStorage(
        CredentialStorage::DiagnosticNamespace::Test
    );

    if (!credentialStorage.begin())
    {
        Serial.println(
            "[CONFIG TEST] Credential storage unavailable"
        );

        return false;
    }

    if (credentialStorage.clearWiFiCredentials() !=
        CredentialResult::Success)
    {
        Serial.println(
            "[CONFIG TEST] Initial credential cleanup failed"
        );

        return false;
    }

    std::unique_ptr<TestFixture> fixture(
        new (std::nothrow) TestFixture{}
    );

    if (!fixture)
    {
        Serial.println(
            "[CONFIG TEST] Fixture allocation failed"
        );

        return false;
    }

    TestStatistics statistics{};

    const uint32_t startTime = millis();

    runIntegrationTests(
        storage,
        credentialStorage,
        registry,
        *fixture,
        statistics
    );

    fixture.reset();

    // Cleanup is performed even if a test failed.

    check(
        statistics,
        credentialStorage.clearWiFiCredentials() ==
            CredentialResult::Success,
        "Final credential cleanup"
    );

    check(
        statistics,
        removeConfigurationFiles(),
        "Final configuration file cleanup"
    );

    Serial.println(
        "========================================"
    );

    Serial.printf(
        "ConfigurationManager tests: %lu passed, %lu failed\r\n",
        static_cast<unsigned long>(statistics.passed),
        static_cast<unsigned long>(statistics.failed)
    );

    Serial.printf(
        "Elapsed: %lu ms\r\n",
        static_cast<unsigned long>(millis() - startTime)
    );

    Serial.println(
        "========================================"
    );

    return statistics.failed == 0;

#endif
}

#endif