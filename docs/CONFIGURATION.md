# Configuration

[ApplicationConfig](../src/config/ApplicationConfig.h) is the typed schema. Version 1 has three groups below `schemaVersion`.

| Group | Contents |
| --- | --- |
| `device` | Device name |
| `services` | Wi-Fi, date/time, ambient light, presence |
| `display` | Brightness, presence behavior, sequence and per-view settings |

Use [production JSON](../data/config.json) and [Wokwi JSON](../data_wokwi/config.json) as runnable examples. [ConfigurationDefaults](../src/config/ConfigurationDefaults.cpp), [ConfigurationLimits](../src/config/ConfigurationLimits.h), [ConfigurationSerializer](../src/config/ConfigurationSerializer.cpp) and [ConfigurationValidator](../src/config/ConfigurationValidator.cpp) own defaults, constraints, JSON conversion and semantic checks. Register views before validating references to them. Keep these sources and both profiles aligned when extending the schema.

## Persistence and recovery

[ConfigurationStorage](../src/config/ConfigurationStorage.cpp) mounts LittleFS without automatic formatting. It manages `/config.json`, `/config.backup.json` and `/config.tmp.json`. Persistence validates and stages a replacement before rotating and promoting files. Load handles backup recovery. Read the storage implementation before changing failure handling or on-disk names.

[ConfigurationManager](../src/config/ConfigurationManager.cpp) loads persistent configuration or uses validated compiled profile defaults. It attempts to persist defaults on first boot when storage reports a missing configuration. It exposes snapshots with revisions and accepts replacements with an expected revision. Treat this as a stale-update check. Coordinate callers if adding concurrent access. Startup applies the snapshot to the existing views and services. A general live-reconfiguration workflow remains open.

## Credentials

[CredentialStorage](../src/config/CredentialStorage.cpp) uses ESP32 Preferences/NVS for Wi-Fi credentials. The configured SSID is separate from the stored credential record. The manager uses stored credentials only when the SSID matches. The Wokwi guest-network path is simulation-specific. Keep passwords and private settings out of JSON images, Git and diagnostic output. Tests must use isolated files and credential storage.

## Regression fixtures

The ConfigurationManager integration suite binds its own storage instance to the reserved paths
`/config.test.json`, `/config.test.backup.json` and `/config.test.tmp.json`. It reuses the normal
staged save, backup rotation and recovery routines. Fixture setup and cleanup remove only those
three paths, including leftovers from an interrupted run. The storage suite also uses reserved
test paths. Both credential suites use `credentialsTest` with synthetic values. The deployed
JSON and the application `credentials` namespace stay in place.
