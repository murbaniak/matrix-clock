#include "DiagnosticsConfig.h"

#include "ConfigurationManagerTest.h"

#if DIAGNOSTICS_LEVEL >= 1

#include "LegacyAmbientLightFixture.h"

#include "../config/ConfigurationManager.h"
#include "../config/ConfigurationStorage.h"
#include "../config/ConfigurationSerializer.h"
#include "../config/CredentialStorage.h"

#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <StreamString.h>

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
            LittleFS.exists(ConfigurationStorage::TestPrimaryPath) ||
            LittleFS.exists(ConfigurationStorage::TestBackupPath) ||
            LittleFS.exists(ConfigurationStorage::TestTemporaryPath);
    }

    bool removeConfigurationFiles()
    {
        const char* paths[] =
        {
            ConfigurationStorage::TestPrimaryPath,
            ConfigurationStorage::TestBackupPath,
            ConfigurationStorage::TestTemporaryPath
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

    void testMigrationAndLocation(
        ConfigurationStorage& storage, CredentialStorage& credentials,
        const ViewRegistry& registry, TestFixture& fixture, TestStatistics& statistics)
    {
        ConfigurationDefaults::apply(fixture.config, ConfigurationProfile::Wokwi);
        std::strcpy(fixture.config.device.name, "Schema One Clock");
        const auto expectedCredentials = makeCredentials("Wokwi-GUEST", "FixturePassword");
        StreamString json;
        JsonDocument legacy;
        if (!ConfigurationSerializer::serialize(fixture.config, json, false) ||
            deserializeJson(legacy, json.c_str()))
        {
            check(statistics, false, "Create migration fixture");
            return;
        }
        legacy["schemaVersion"] = 1;
        useLegacyTextView(legacy);
        useLegacyWiFi(legacy);
        useLegacyTemperatureUnits(legacy);
        useLegacyRegionalFields(legacy);
        useLegacyAmbientLight(legacy);
        for (auto entry : legacy["display"]["sequence"].as<JsonArray>())
            entry["enabled"] = true;
        legacy["display"].remove("settingsMenu");
        legacy["display"].remove("brightnessOverlay");
        legacy["display"]["brightness"].remove("manualPercent");
        legacy["display"]["brightness"].remove("automaticCorrectionPercent");
        legacy["display"]["brightness"]["manualLevel"] = 255;
        legacy["display"]["views"]["scrolling"]["pixelsPerSecond"] = 15;
        for (JsonPair pair : legacy["display"]["views"].as<JsonObject>())
        {
            JsonObject view = pair.value().as<JsonObject>();
            view["color"] = view["foregroundColor"];
            view.remove("mode");
            view.remove("durationPolicy");
            view.remove("minimumDurationMs");
            view.remove("maximumDurationMs");
            view.remove("foregroundColor");
            view.remove("foregroundBrightness");
            view.remove("backgroundColor");
            view.remove("backgroundBrightness");
            for (const char* property : {"alignment", "overflow", "scrollMode", "scrollSpeed",
                                         "scrollStartDelayMs", "scrollEndDelayMs", "scrollGapPixels"})
                view.remove(property);
        }
        legacy["display"].remove("manualViewTimeoutMs");
        legacy["device"].remove("location");
        legacy["services"].remove("weather");

        {
            // Write only the isolated backup to exercise recovery before migration.
            File backup = LittleFS.open(ConfigurationStorage::TestBackupPath, FILE_WRITE);
            if (!backup || serializeJson(legacy, backup) != measureJson(legacy) ||
                credentials.saveWiFiCredentials(expectedCredentials) != CredentialResult::Success)
            {
                check(statistics, false, "Seed legacy backup and test credentials");
                return;
            }
        }

        std::unique_ptr<ConfigurationManager> manager(
            new (std::nothrow) ConfigurationManager(storage, credentials));
        if (!manager || !manager->begin(ConfigurationProfile::Wokwi, registry, fixture.validation))
        {
            check(statistics, false, "Recover and migrate legacy backup");
            return;
        }

        uint32_t revision = 0;
        check(statistics,
              manager->getSnapshot(fixture.snapshot, revision) &&
              fixture.snapshot.schemaVersion == ConfigurationLimits::SchemaVersion &&
              std::strcmp(fixture.snapshot.device.name, "Schema One Clock") == 0 &&
              !fixture.snapshot.device.location.resolved &&
              fixture.snapshot.display.manualViewTimeoutMs == 5000 &&
              fixture.snapshot.display.brightness.manualPercent == 100,
              "Migration retains the old device name and adds unresolved location");

        bool migratedOnRead = true;
        check(statistics, storage.load(ConfigurationStorage::TestPrimaryPath, fixture.config, registry,
                                      fixture.validation, &migratedOnRead) ==
                          ConfigurationStorageResult::Success && !migratedOnRead &&
                          fixture.config.sensors.presence.inactivityTimeoutMs == 30000 &&
                          LittleFS.exists(ConfigurationStorage::TestBackupPath),
              "Migration persists the Wokwi presence timeout and retains the original backup");

        auto generation = manager->locationResolutionRequest().generation;
        LocationConfig resolved = fixture.snapshot.device.location;
        std::strcpy(resolved.name, "Fixture");
        resolved.resolved = true;
        resolved.latitude = resolved.longitude = 0;
        LocationConfig other = resolved;
        std::strcpy(other.searchTerm, "9999");
        check(statistics, manager->commitResolvedLocation(other, generation, registry) ==
                          UpdateResult::RevisionConflict,
              "Reject location result for different postcode");
        check(statistics, manager->commitResolvedLocation(resolved, generation - 1, registry) ==
                          UpdateResult::RevisionConflict,
              "Reject stale resolution revision");

        std::strcpy(fixture.snapshot.device.location.searchTerm, "9999");
        check(statistics, manager->replaceConfiguration(fixture.snapshot, revision, registry, fixture.validation) ==
                              UpdateResult::Success &&
                          manager->getSnapshot(fixture.snapshot, revision),
              "Change lookup inputs during resolution");
        std::strcpy(fixture.snapshot.device.location.searchTerm, resolved.searchTerm);
        check(statistics, manager->replaceConfiguration(fixture.snapshot, revision, registry, fixture.validation) ==
                              UpdateResult::Success &&
                          manager->commitResolvedLocation(resolved, generation, registry) == UpdateResult::RevisionConflict,
              "Changing location away and back invalidates prior lookup");
        generation = manager->locationResolutionRequest().generation;
        const auto settingsBeforeLookup = manager->editableSettings();
        check(statistics, manager->applySetting({SettingProperty::DateMode, settingsBeforeLookup.get(SettingProperty::DateMode),
                                                 ChoiceValue{1}}, 20, registry) == UpdateResult::Success &&
                          manager->commitBrightness({90, 0}, registry) == UpdateResult::Success &&
                          manager->getSnapshot(fixture.snapshot, revision) &&
                          manager->locationResolutionRequest().generation == generation,
              "Unrelated view and brightness changes preserve current lookup");

        check(statistics, LittleFS.mkdir(ConfigurationStorage::TestTemporaryPath),
              "Create blocked staging path");
        check(statistics, manager->commitResolvedLocation(resolved, generation, registry) ==
                          UpdateResult::PersistenceFailed &&
                          manager->getRevision() == revision,
              "Failed persistence leaves the revision unchanged");
        if (!LittleFS.rmdir(ConfigurationStorage::TestTemporaryPath))
        {
            check(statistics, false, "Remove blocked fixture staging path");
            return;
        }
        check(statistics, manager->commitResolvedLocation(resolved, generation, registry) ==
                          UpdateResult::Success &&
                          storage.loadConfiguration(fixture.snapshot, registry, fixture.validation) ==
                          ConfigurationStorageResult::Success &&
                          fixture.snapshot.device.location.resolved &&
                          fixture.snapshot.device.location.latitude == 0 &&
                          std::strcmp(fixture.snapshot.device.location.name, "Fixture") == 0 &&
                          std::strcmp(fixture.snapshot.device.name, "Schema One Clock") == 0,
              "Commit resolved zero coordinates together with the location name");
        check(statistics, fixture.snapshot.display.brightness.manualPercent == 90 &&
                          manager->editableSettings().viewModes[1] == ViewMode::Manual &&
                          manager->commitResolvedLocation(resolved, generation, registry) == UpdateResult::RevisionConflict,
              "Resolution preserves changes and rejects duplicate delivery");
        check(statistics, manager->persistSettings(5020, registry, {}) == UpdateResult::Success,
              "Persist deferred view setting independently of weather resolution");

        const uint32_t beforeBrightness = manager->getRevision();
        check(statistics, manager->commitBrightness({75, 0}, registry) == UpdateResult::Success &&
                          manager->commitBrightness({75, 0}, registry) == UpdateResult::Success &&
                          manager->getRevision() == beforeBrightness + 1 &&
                          manager->commitBrightness({0, 140}, registry) == UpdateResult::Success &&
                          storage.loadConfiguration(fixture.snapshot, registry, fixture.validation) ==
                          ConfigurationStorageResult::Success &&
                          fixture.snapshot.display.brightness.manualPercent == 75 &&
                          fixture.snapshot.display.brightness.automaticCorrectionPercent == 140 &&
                          fixture.snapshot.device.location.resolved,
              "Brightness patches survive reload, preserve location and skip unchanged writes");

        const auto oldSettings = manager->editableSettings();
        const SettingChange timeout{SettingProperty::ManualViewTimeout, oldSettings.manualViewTimeoutMs,
                                    uint32_t{17000}};
        const SettingChange blink{SettingProperty::BlinkColon, oldSettings.blinkColon,
                                  !oldSettings.blinkColon};
        check(statistics, manager->applySetting(timeout, 100, registry) == UpdateResult::Success &&
                          manager->editableSettings().manualViewTimeoutMs == 17000 &&
                          manager->applySetting(timeout, 200, registry) == UpdateResult::RevisionConflict &&
                          manager->commitBrightness({80, 0}, registry) == UpdateResult::Success &&
                          storage.loadConfiguration(fixture.snapshot, registry, fixture.validation) ==
                          ConfigurationStorageResult::Success &&
                          fixture.snapshot.display.manualViewTimeoutMs == oldSettings.manualViewTimeoutMs &&
                          fixture.snapshot.display.brightness.manualPercent == 80,
              "Targeted update applies in memory and an intervening brightness save preserves its deferral");

        const SettingChange invalid{SettingProperty::ManualViewTimeout, uint32_t{17000}, uint32_t{0}};
        check(statistics, manager->applySetting(invalid, 300, registry) == UpdateResult::ValidationFailed &&
                          manager->applySetting(blink, 400, registry) == UpdateResult::Success &&
                          !manager->settingsSaveReady(5399) && manager->settingsSaveReady(5400) &&
                          LittleFS.mkdir(ConfigurationStorage::TestTemporaryPath),
              "Unrelated edit applies and restarts one shared deadline");
        check(statistics, manager->persistSettings(5400, registry, {}) == UpdateResult::PersistenceFailed &&
                          !manager->settingsSaveReady(10399),
              "A failed deferred save retains the changes and backs off");
        if (!LittleFS.rmdir(ConfigurationStorage::TestTemporaryPath))
        {
            check(statistics, false, "Remove blocked settings staging path");
            return;
        }
        check(statistics, manager->persistSettings(10400, registry, {0, 150}) == UpdateResult::Success &&
                          storage.loadConfiguration(fixture.snapshot, registry, fixture.validation) ==
                          ConfigurationStorageResult::Success &&
                          fixture.snapshot.display.manualViewTimeoutMs == 17000 &&
                          fixture.snapshot.display.views.time.blinkColon == !oldSettings.blinkColon &&
                          fixture.snapshot.display.brightness.automaticCorrectionPercent == 150 &&
                          fixture.snapshot.device.location.resolved &&
                          !manager->settingsSaveReady(15400),
              "Retry persists the latest settings and due brightness together");

        WiFiCredentials restored{};
        check(statistics, credentials.loadWiFiCredentials(restored) == CredentialResult::Success &&
                          credentialsMatch(restored, expectedCredentials),
              "Migration and resolved-location persistence preserve test credentials");

        const auto settings = manager->editableSettings();
        const SettingChange format{SettingProperty::TimeFormat, ChoiceValue{static_cast<uint8_t>(settings.use24HourFormat)},
                                   ChoiceValue{static_cast<uint8_t>(!settings.use24HourFormat)}};
        check(statistics, manager->applySetting(format, 11000, registry) == UpdateResult::Success &&
                          LittleFS.mkdir(ConfigurationStorage::TestTemporaryPath),
              "Stage confirmed edit and block the Restart write");
        check(statistics, manager->flushForRestart(11001, registry, {65, 0}) == UpdateResult::PersistenceFailed,
              "Restart flush reports the blocked write without dropping the confirmed edit");
        if (!LittleFS.rmdir(ConfigurationStorage::TestTemporaryPath))
        {
            check(statistics, false, "Remove blocked Restart staging path");
            return;
        }
        check(statistics, manager->flushForRestart(11002, registry, {65, 0}) == UpdateResult::Success &&
                          storage.loadConfiguration(fixture.snapshot, registry, fixture.validation) ==
                              ConfigurationStorageResult::Success &&
                          fixture.snapshot.display.use24HourFormat != settings.use24HourFormat &&
                          fixture.snapshot.display.brightness.manualPercent == 65,
              "Restart flushes confirmed settings and pending brightness before the deadline");

        auto& sequence = fixture.snapshot.display.sequence;
        sequence.entryCount = 4;
        fixture.snapshot.display.views.text.mode = ViewMode::Manual;
        const SettingChange makeAuto{SettingProperty::TextMode, ChoiceValue{1}, ChoiceValue{0}};
        uint8_t appended = NormalViewCount;
        check(statistics, manager->replaceConfiguration(fixture.snapshot, manager->getRevision(),
                                                         registry, fixture.validation) == UpdateResult::Success &&
                          manager->applySetting(makeAuto, 11020, registry, &appended) == UpdateResult::Success &&
                          appended == normalViewIndex("text") &&
                          manager->applySetting(makeAuto, 11021, registry) == UpdateResult::RevisionConflict &&
                          manager->getSnapshot(fixture.snapshot, revision) && sequence.entryCount == 5 &&
                          std::strcmp(sequence.entries[4].id, "text") == 0 &&
                          sequence.entries[4].durationMs == DisplaySequenceConfig::DefaultDurationsMs[4],
              "Enabling an absent auto view appends its factory slot once");

        check(statistics, manager->commitBrightness({70, 0}, registry) == UpdateResult::Success &&
                          storage.loadConfiguration(fixture.snapshot, registry, fixture.validation) ==
                              ConfigurationStorageResult::Success &&
                          sequence.entryCount == 4 && fixture.snapshot.display.views.text.mode == ViewMode::Manual &&
                          manager->persistSettings(16020, registry, {75, 0}) == UpdateResult::Success &&
                          storage.loadConfiguration(fixture.snapshot, registry, fixture.validation) ==
                              ConfigurationStorageResult::Success &&
                          sequence.entryCount == 5 && fixture.snapshot.display.views.text.mode == ViewMode::Auto &&
                          fixture.snapshot.display.brightness.manualPercent == 75,
              "Availability and appended slot defer together and can save with brightness");

        fixture.snapshot.display.views.text.mode = ViewMode::Manual;
        for (size_t i = 4; i < ConfigurationLimits::MaxDisplaySequenceEntries; ++i)
            sequence.entries[i] = sequence.entries[0];
        sequence.entryCount = ConfigurationLimits::MaxDisplaySequenceEntries;
        check(statistics, manager->replaceConfiguration(fixture.snapshot, manager->getRevision(),
                                                         registry, fixture.validation) == UpdateResult::Success &&
                          manager->applySetting(makeAuto, 16021, registry) == UpdateResult::ValidationFailed &&
                          manager->editableSettings().viewModes[4] == ViewMode::Manual &&
                          manager->getSnapshot(fixture.snapshot, revision) &&
                          sequence.entryCount == ConfigurationLimits::MaxDisplaySequenceEntries,
              "Full sequence rejects append and auto mode atomically");

        const auto views = manager->editableSettings();
        auto lastView = views;
        lastView.viewModes = {ViewMode::Auto, ViewMode::Off, ViewMode::Off, ViewMode::Off, ViewMode::Off};
        lastView.apply(fixture.snapshot);
        check(statistics, manager->replaceConfiguration(fixture.snapshot, manager->getRevision(),
                                                        registry, fixture.validation) == UpdateResult::Success &&
                          manager->applySetting({SettingProperty::ClockMode, ChoiceValue{0}, ChoiceValue{2}}, 11002, registry) ==
                              UpdateResult::ValidationFailed,
              "Configuration owner rejects disabling the last normal view");

        const auto beforeSensors = manager->editableSettings();
        const auto sensorRevision = manager->getRevision();
        check(statistics,
              manager->applySetting({SettingProperty::PresenceEnabled, true, true}, 20000, registry) ==
                  UpdateResult::Success && manager->getRevision() == sensorRevision &&
              !manager->settingsSaveReady(25000) &&
              manager->applySetting({SettingProperty::PresenceEnabled, true, false}, 20000, registry) ==
                  UpdateResult::Success &&
              manager->applySetting({SettingProperty::AmbientLightEnabled, true, false}, 20000, registry) ==
                  UpdateResult::Success &&
              manager->applySetting({SettingProperty::PresenceEnabled, true, false}, 20000, registry) ==
                  UpdateResult::RevisionConflict &&
              !manager->presenceConfig().enabled && !manager->ambientLightConfig().enabled &&
              !manager->settingsSaveReady(24999),
              "Sensor menu patches apply immediately, reject conflicts and defer writes");
        check(statistics,
              manager->commitBrightness({80, 0}, registry) == UpdateResult::Success &&
              storage.loadConfiguration(fixture.snapshot, registry, fixture.validation) == ConfigurationStorageResult::Success &&
              fixture.snapshot.sensors.presence.enabled && fixture.snapshot.sensors.ambientLight.enabled &&
              manager->persistSettings(25000, registry, {}) == UpdateResult::Success &&
              storage.loadConfiguration(fixture.snapshot, registry, fixture.validation) == ConfigurationStorageResult::Success &&
              !fixture.snapshot.sensors.presence.enabled && !fixture.snapshot.sensors.ambientLight.enabled &&
              fixture.snapshot.sensors.presence.inactivityTimeoutMs == beforeSensors.presenceInactivityTimeoutMs &&
              fixture.snapshot.sensors.presence.dimBrightnessPercent == beforeSensors.presenceDimBrightnessPercent &&
              fixture.snapshot.display.brightness.mode == beforeSensors.brightnessMode,
              "An intervening save preserves deferral, and sensor persistence preserves hidden values");
        const auto temperatureBefore = manager->temperatureSensorConfig();
        check(statistics,
              manager->applySetting({SettingProperty::TemperatureUnit, ChoiceValue{0}, ChoiceValue{1}}, 26000, registry) ==
                  UpdateResult::Success &&
              manager->applySetting({SettingProperty::TemperatureEnabled, true, false}, 26000, registry) ==
                  UpdateResult::Success &&
              manager->applySetting({SettingProperty::TemperatureEnabled, true, false}, 26001, registry) ==
                  UpdateResult::RevisionConflict &&
              !manager->temperatureSensorConfig().enabled &&
              manager->commitBrightness({75, 0}, registry) == UpdateResult::Success &&
              storage.loadConfiguration(fixture.snapshot, registry, fixture.validation) == ConfigurationStorageResult::Success &&
              fixture.snapshot.sensors.temperature.enabled &&
              fixture.snapshot.display.temperatureUnit == TemperatureUnit::Celsius &&
              manager->persistSettings(31000, registry, {}) == UpdateResult::Success &&
              storage.loadConfiguration(fixture.snapshot, registry, fixture.validation) == ConfigurationStorageResult::Success &&
              !fixture.snapshot.sensors.temperature.enabled &&
              fixture.snapshot.sensors.temperature.sampleIntervalMs == temperatureBefore.sampleIntervalMs &&
              fixture.snapshot.display.temperatureUnit == TemperatureUnit::Fahrenheit,
              "Temperature menu changes preserve deferred persistence and hidden acquisition settings");


        check(statistics, manager->factoryReset(registry, fixture.validation, true) == UpdateResult::Success &&
                          credentials.resetMarker() == ResetMarker::Pending && manager->resetLocked() &&
                          storage.loadConfiguration(fixture.snapshot, registry, fixture.validation) ==
                              ConfigurationStorageResult::Success &&
                          fixture.snapshot.display.temperatureUnit == TemperatureUnit::Fahrenheit,
              "Preparing a reset journals intent without replacing the stored configuration");

        if (!LittleFS.mkdir(ConfigurationStorage::TestTemporaryPath))
        {
            check(statistics, false, "Block isolated reset staging");
            return;
        }
        check(statistics, manager->factoryReset(registry, fixture.validation) == UpdateResult::ResetPending &&
                          credentials.resetMarker() == ResetMarker::Pending && manager->resetLocked() &&
                          manager->applySetting(blink, 12000, registry) == UpdateResult::ResetPending,
              "Interrupted reset keeps its marker and blocks configuration writes");
        if (!LittleFS.rmdir(ConfigurationStorage::TestTemporaryPath))
        {
            check(statistics, false, "Remove blocked reset staging path");
            return;
        }

        constexpr char AssetPath[] = "/step273ResetAsset.test";
        bool ownsAsset = false;
        if (!LittleFS.exists(AssetPath))
        {
            File asset = LittleFS.open(AssetPath, FILE_WRITE);
            ownsAsset = static_cast<bool>(asset);
            check(statistics, ownsAsset && asset.write(uint8_t{61}) == 1,
                  "Seed an unrelated fixture asset");
        }
        Preferences preferences;
        const bool namespaceOpened = preferences.begin("credentialsTest", false);
        const bool ownsSentinel = namespaceOpened && !preferences.isKey("resetSentinel") &&
                                  preferences.putUChar("resetSentinel", 61) == 1;
        check(statistics, ownsSentinel, "Seed an unrelated diagnostic NVS key");

        manager.reset(new (std::nothrow) ConfigurationManager(storage, credentials));
        check(statistics, manager && manager->begin(ConfigurationProfile::Production, registry, fixture.validation) &&
                          manager->getSnapshot(fixture.snapshot, revision) &&
                          std::strcmp(fixture.snapshot.device.name, "Schema One Clock") != 0 &&
                          fixture.snapshot.display.views.modes() == ViewsConfig{}.modes() &&
                          credentials.resetMarker() == ResetMarker::Clear &&
                          credentials.loadWiFiCredentials(restored) == CredentialResult::CredentialsNotFound &&
                          !LittleFS.exists(ConfigurationStorage::TestBackupPath) &&
                          !LittleFS.exists(ConfigurationStorage::TestTemporaryPath),
              "Boot completes an interrupted reset using defaults and removes stale config and credentials");

        ConfigurationDefaults::apply(fixture.config, ConfigurationProfile::Production);
        StreamString expectedDefaults;
        StreamString restoredDefaults;
        check(statistics, manager && manager->isInitialized() &&
                          ConfigurationSerializer::serialize(fixture.config, expectedDefaults, false) &&
                          ConfigurationSerializer::serialize(fixture.snapshot, restoredDefaults, false) &&
                          std::strcmp(expectedDefaults.c_str(), restoredDefaults.c_str()) == 0,
              "Interrupted reset restores the complete compiled configuration");
        if (ownsAsset)
        {
            File asset = LittleFS.open(AssetPath, FILE_READ);
            check(statistics, asset && asset.read() == 61, "Reset preserves unrelated LittleFS data");
            asset.close();
            check(statistics, LittleFS.remove(AssetPath), "Remove the unrelated fixture asset");
        }
        if (ownsSentinel)
        {
            check(statistics, preferences.getUChar("resetSentinel") == 61,
                  "Reset preserves unrelated NVS data");
            check(statistics, preferences.remove("resetSentinel"), "Remove the diagnostic NVS key");
        }
        if (namespaceOpened)
            preferences.end();

        JsonDocument schema17;
        if (!manager || !ConfigurationSerializer::buildDocument(fixture.snapshot, schema17) ||
            credentials.saveWiFiCredentials(expectedCredentials) != CredentialResult::Success)
        {
            check(statistics, false, "Build schema 17 Wi-Fi migration fixture");
            return;
        }
        useLegacyTextView(schema17);
        schema17["schemaVersion"] = 17;
        schema17["services"]["wifi"]["ssid"] = "Different-Legacy-Network";
        schema17["services"]["wifi"]["channel"] = 11;
        schema17["services"]["wifi"]["pollIntervalMs"] = 375;
        {
            File primary = LittleFS.open(ConfigurationStorage::TestPrimaryPath, FILE_WRITE);
            if (!primary || serializeJson(schema17, primary) != measureJson(schema17))
            {
                check(statistics, false, "Write schema 17 Wi-Fi migration fixture");
                return;
            }
        }
        check(statistics, manager->begin(ConfigurationProfile::Wokwi, registry, fixture.validation) &&
                          manager->getSnapshot(fixture.snapshot, revision) &&
                          fixture.snapshot.schemaVersion == ConfigurationLimits::SchemaVersion &&
                          fixture.snapshot.services.wifi.pollIntervalMs == 375 &&
                          manager->getWiFiCredentials(restored) && credentialsMatch(restored, expectedCredentials) &&
                          credentials.loadWiFiCredentials(restored) == CredentialResult::Success &&
                          credentialsMatch(restored, expectedCredentials),
              "Schema 17 migration ignores the legacy SSID and preserves NVS credentials and Wi-Fi timing");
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
            LittleFS.exists(ConfigurationStorage::TestPrimaryPath),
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
            fixture.snapshot.sensors.presence.inactivityTimeoutMs == 30000,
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

        fixture.config.services.wifi.pollIntervalMs = 350;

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
            LittleFS.exists(ConfigurationStorage::TestBackupPath),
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

#if DIAGNOSTICS_LEVEL >= 2
        // ------------------------------------------------
        // 6. Reject malformed credentials
        // ------------------------------------------------

        const WiFiCredentials malformed =
            makeCredentials(
                "",
                "InvalidFixturePassword"
            );

        const uint32_t beforeRejection =
            manager->getRevision();

        check(
            statistics,
            manager->replaceWiFiCredentials(
                malformed,
                beforeRejection
            ) == UpdateResult::InvalidCredentials,
            "Malformed credentials rejected"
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
        // 8. Change non-sensitive Wi-Fi settings
        // ------------------------------------------------

        fixture.config = fixture.snapshot;

        fixture.config.services.wifi.pollIntervalMs = 450;

        const auto wifiChangeResult =
            manager->replaceConfiguration(
                fixture.config,
                manager->getRevision(),
                registry,
                fixture.validation
            );

        check(
            statistics,
            wifiChangeResult == UpdateResult::Success,
            "Wi-Fi service settings changed"
        );

        if (wifiChangeResult != UpdateResult::Success)
        {
            return;
        }

        check(
            statistics,
            manager->hasWiFiCredentials(),
            "Service settings preserve active credentials"
        );

        check(
            statistics,
            manager->getWiFiCredentials(restored) &&
            credentialsMatch(restored, credentials),
            "Active credentials unchanged"
        );

        check(
            statistics,
            credentialStorage.loadWiFiCredentials(
                restored
            ) == CredentialResult::Success &&
            credentialsMatch(restored, credentials),
            "Service settings preserve the NVS record"
        );

        // ------------------------------------------------
        // 9. Verify credentials after reopening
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

        const bool credentialsReopened =
            manager->begin(
                ConfigurationProfile::Production,
                registry,
                fixture.validation
            );

        check(
            statistics,
            credentialsReopened,
            "Manager reopened after Wi-Fi service setting change"
        );

        if (!credentialsReopened)
        {
            return;
        }

        check(
            statistics,
            manager->getWiFiCredentials(restored) && credentialsMatch(restored, credentials),
            "NVS credentials remain authoritative after restarting"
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

#endif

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

Diagnostics::Result ConfigurationManagerTest::run(
    const ViewRegistry& registry)
{
#ifndef WOKWI_SIMULATION

    Serial.println(
        "[CONFIG TEST] Skipped: Wokwi only"
    );

    return Diagnostics::Result::Skipped;

#else

    ConfigurationStorage storage(ConfigurationStorage::DiagnosticPaths::Test);
    if (!storage.begin())
    {
        return Diagnostics::Result::Incomplete;
    }

    // Remove only reserved diagnostic fixtures left by an interrupted run.
    if (!removeConfigurationFiles())
    {
        Serial.println(
            "[CONFIG TEST] Diagnostic fixture cleanup failed"
        );

        return Diagnostics::Result::Incomplete;
    }

    CredentialStorage credentialStorage(
        CredentialStorage::DiagnosticNamespace::Test
    );

    if (!credentialStorage.begin())
    {
        Serial.println(
            "[CONFIG TEST] Credential storage unavailable"
        );

        return Diagnostics::Result::Incomplete;
    }

    if (credentialStorage.clearWiFiCredentials() !=
        CredentialResult::Success)
    {
        Serial.println(
            "[CONFIG TEST] Initial credential cleanup failed"
        );

        return Diagnostics::Result::Incomplete;
    }

    std::unique_ptr<TestFixture> fixture(
        new (std::nothrow) TestFixture{}
    );

    if (!fixture)
    {
        Serial.println(
            "[CONFIG TEST] Fixture allocation failed"
        );

        return Diagnostics::Result::Incomplete;
    }

    TestStatistics statistics{};

#if DIAGNOSTICS_LEVEL >= 2
    const uint32_t startTime = millis();
#endif

    runIntegrationTests(
        storage,
        credentialStorage,
        registry,
        *fixture,
        statistics
    );

    if (removeConfigurationFiles() &&
        credentialStorage.clearWiFiCredentials() == CredentialResult::Success)
    {
        testMigrationAndLocation(storage, credentialStorage, registry, *fixture, statistics);
    }
    else
    {
        check(statistics, false, "Reset isolated fixtures before migration tests");
    }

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

#if DIAGNOSTICS_LEVEL >= 2
    Serial.printf("[CONFIG TEST] Integration elapsed: %lu ms\r\n",
                  static_cast<unsigned long>(millis() - startTime));
#endif

    return statistics.failed == 0 ? Diagnostics::Result::Passed : Diagnostics::Result::Failed;

#endif
}

#endif
