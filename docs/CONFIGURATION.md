# Configuration

[ApplicationConfig](../src/config/ApplicationConfig.h) is the typed schema. Version 7 has three groups below `schemaVersion`.

| Group | Contents |
| --- | --- |
| `device` | Device name and geographical location |
| `services` | Wi-Fi, date/time, ambient light, presence, weather |
| `display` | Brightness, presence behavior, sequence, manual view timeout and per-view settings |

Use [production JSON](../data/config.json) and [Wokwi JSON](../data_wokwi/config.json) as runnable examples. [ConfigurationDefaults](../src/config/ConfigurationDefaults.cpp), [ConfigurationLimits](../src/config/ConfigurationLimits.h), [ConfigurationSerializer](../src/config/ConfigurationSerializer.cpp) and [ConfigurationValidator](../src/config/ConfigurationValidator.cpp) own defaults, constraints, JSON conversion and semantic checks. Register views before validating references to them. Keep these sources and both profiles aligned when extending the schema.

## Persistence and recovery

[ConfigurationStorage](../src/config/ConfigurationStorage.cpp) mounts LittleFS without automatic formatting. It manages `/config.json`, `/config.backup.json` and `/config.tmp.json`. Persistence validates and stages a replacement before rotating and promoting files. Load handles backup recovery. Read the storage implementation before changing failure handling or on-disk names.

[ConfigurationManager](../src/config/ConfigurationManager.cpp) loads persistent configuration or uses validated compiled profile defaults. It attempts to persist defaults on first boot when storage reports a missing configuration. It exposes snapshots with revisions and accepts replacements with an expected revision. Treat this as a stale-update check. Coordinate callers if adding concurrent access. Startup applies the snapshot to the existing views and services. A general live-reconfiguration workflow remains open.

The primary, backup and staging files are each limited to 16 KiB. Together they require
at most 48 KiB of file data. The host LittleFS packer successfully stored all three at
their size limits in the new 128 KiB partition, using the same 4 KiB blocks and 256-byte
pages as PlatformIO. This checks configuration capacity including filesystem overhead.
[Flash layout](HARDWARE.md#flash-layout)

## Credentials

[CredentialStorage](../src/config/CredentialStorage.cpp) uses ESP32 Preferences/NVS for Wi-Fi credentials. The configured SSID is separate from the stored credential record. The manager uses stored credentials only when the SSID matches. The Wokwi guest-network path is simulation-specific. Keep passwords and private settings out of JSON images, Git and diagnostic output. Tests must use isolated files and credential storage.

## Regression fixtures

The ConfigurationManager integration suite binds its own storage instance to the reserved paths
`/config.test.json`, `/config.test.backup.json` and `/config.test.tmp.json`. It reuses the normal
staged save, backup rotation and recovery routines. Fixture setup and cleanup remove only those
three paths, including leftovers from an interrupted run. The storage suite also uses reserved
test paths. Both credential suites use `credentialsTest` with synthetic values. The deployed
JSON and the application `credentials` namespace stay in place.

## Device location and weather

Location is shared by providers. The required properties below show three valid location objects
and how to request a new lookup. The Zurich coordinates shown are from the public geocoding
response observed during development. The manually resolved example demonstrates that zero is
a valid coordinate.

```json
{"countryCode":"CH","postalCode":"8001","name":"","latitude":null,"longitude":null}
```

```json
{"countryCode":"CH","postalCode":"8001","name":"Zurich","latitude":47.36667,"longitude":8.55}
```

```json
{"countryCode":"","postalCode":"","name":"","latitude":0,"longitude":0}
```

```json
{"countryCode":"CH","postalCode":"8134","name":"","latitude":null,"longitude":null}
```

Both coordinate properties are required. Two JSON nulls mean unresolved. Two finite numbers
mean resolved and must fit latitude [-90, 90] and longitude [-180, 180]. Mixed pairs and
other JSON types are invalid. The internal `resolved` flag is derived from the pair and is
rejected as an unknown JSON property. The location name accepts up to 63 UTF-8 bytes without
ASCII controls. Keep it empty while unresolved. An unresolved location requires an assigned
uppercase ISO 3166-1 alpha-2 country code and a postcode of up to 16 characters with at least
one ASCII letter or digit. Spaces, hyphens and periods are allowed. Resolved locations may
omit metadata values by supplying empty strings. To change a postcode in JSON, clear the name
and set both coordinates to null. The manager clears the old resolution when the key changes
through its update API. The timezone setting is independent.

Weather defaults to enabled with provider `openMeteo`. The update interval is 15 minutes
(allowed 5 minutes to 24 hours). The retry interval is 1 minute (allowed 30 seconds through the
update interval). The request timeout is 10 seconds (allowed 1 to 30 seconds). Data expires after
60 minutes by default. Its timeout must exceed the update interval and be at most 48 hours.
Only a unique exact postcode association in the configured country is resolved automatically.
For ambiguous or uncovered postcodes, supply resolved coordinates manually.

## Display sequence

`display.manualViewTimeoutMs` is a required positive integer in milliseconds. The compiled
default and both deployable profiles use 5000.

| Entry | Automatic | SELECT short press |
| --- | --- | --- |
| Enabled, positive duration | Yes | Yes |
| Enabled, zero duration | No | Yes |
| Disabled, any duration | No | No |

At least one enabled entry must have a positive duration. Entries keep their listed order
and may repeat view IDs. Every manual selection starts a fresh one-shot timeout. When it
expires, automatic cycling starts at the first enabled positive-duration entry.

## View appearance

Each object under `display.views` defines flat `foregroundColor`, `foregroundBrightness`,
`backgroundColor` and `backgroundBrightness` properties. Colors use `#RRGGBBWW`.
Brightness values are integers from 0 through 255. The defaults are the view's original
foreground color at 255 and black background at 0.

The renderer scales foreground and background independently. Foreground pixels replace
background pixels. Global brightness then applies to the complete frame under the existing
power limit. To test an off display with a static configuration, set global brightness mode
to `automatic` and set both `minimumLevel` and `fallbackLevel` to 0.

## Content presentation

All view objects under `display.views` accept these flat properties.

| Property | Valid values | Default |
| --- | --- | --- |
| `alignment` | `left`, `center`, `right` | `center` |
| `overflow` | `clip`, `scroll` | `clip` |
| `scrollMode` | `once`, `loop`, `bounce` | `bounce` |
| `scrollSpeed` | 1 to 65,535 pixels per second | 10 |
| `scrollStartDelayMs` | 0 to 4,294,967,295 ms | 1000 |
| `scrollEndDelayMs` | 0 to 4,294,967,295 ms | 1000 |
| `scrollGapPixels` | 0 to 65,535 pixels | 5 |

Content that fits uses alignment and stays still. Oversized clipped content also uses
alignment. Oversized scrolling content starts at its left edge. Once stops when the
right edge becomes visible. Bounce pauses at both ends. Loop uses the gap between
repetitions and applies the start delay only at activation or reset. View durations
and display sequence behavior remain unchanged.

Centered, clipped temperature views use their established split icon and right-aligned
value layout. A different alignment or scroll overflow presents the icon and value as
one measured run inside the one-pixel margins.

The scrolling text view uses these same settings. Schemas 5 and later use `scrollSpeed` and
rejects `pixelsPerSecond`. The `legacyMarquee` runtime flag was removed. Compatibility
with older scrolling configurations is handled during schema migration.

## Global brightness and feedback

`display.brightness.mode` selects `manual` or `automatic`. `manualPercent` ranges
from 5 to 100 and changes in steps of five percentage points. The firmware converts it
to the 0?255 range at the display boundary. `automaticCorrectionPercent` ranges from 25 to 200,
defaults to 100 and changes in steps of ten percentage points. Automatic correction
currently has no effect on actual LED brightness because ambient light measurement
and the automatic brightness algorithm are pending. Automatic mode uses the configured
fallback. The two percentages are stored independently.

`display.brightnessOverlay` has a positive `durationMs` (default 3000) plus the flat
appearance and presentation fields used by views. Its defaults are white on black,
foreground/background brightness 255/0, center alignment, scroll overflow, bounce mode,
10 pixels per second, 500 ms at each endpoint, and a five-pixel loop gap. The timeout can
extend to cover the latest forward traversal and endpoint delay. The overlay uses global
brightness and power limiting.

## Physical settings menu

`display.settingsMenu.inactivityTimeoutMs` is a positive integer and defaults to
60000. Its nested `appearance` object uses the same color, relative brightness and
presentation properties as the views. Defaults are cyan (`#00FFFF00`) at brightness
255 on black at 0, centered alignment, scroll overflow, bounce mode, 10 pixels per
second, 500 ms start and end delays, and a five-pixel loop gap.
Hex RGBW colors are supported. Named colors are planned for Step 27.5. Menu navigation
and Exit leave configuration values unchanged. The optional sibling
`editingForegroundColor` defaults to amber (`#FFBF0000`) for edits and confirmations.
The schema remains 7. Original schema 7 documents load with the default, and a save
writes the field explicitly. Earlier Step 27.1 firmware uses strict property validation,
so remove the field from a backup before downgrading to that firmware.

The initial bindings edit `display.brightness.mode`, `display.manualViewTimeoutMs`
in 1000 ms increments, and `display.views.time.blinkColon`. These use existing
configuration properties. A confirmed edit applies in memory first. A shared save is
eligible five seconds after the latest confirmed change, and failed writes are retried.
A draft or an unchanged confirmation schedules no write. On a concurrent change to the
same property, the menu reports CONFLICT. Cancel and reopen the editor to load the
current value.

## Schema migration

Versions 1 through 6 use their respective property and type rules and migrate to version 7.
Migration adds default menu configuration and preserves the settings already present in
schema 6, including brightness and overlay values. Versions before 6 also receive
brightness conversion and feedback defaults.
The old `manualLevel` maps to its nearest percentage, with a floor of 5%. Migration also
adds automatic correction at 100% and the default overlay. Schemas before 5 receive
presentation defaults.
For the scrolling text view, migration from schemas before 5 maps legacy `pixelsPerSecond` to `scrollSpeed` and selects left
alignment, scroll overflow, loop mode, zero delays, and a display-width gap. This keeps
the speed and spacing of the former marquee. With generic presentation, oversized
text starts at its left edge and text that fits stays static. Version 4 appearance
values are preserved. For versions 1 through 3,
each view's `color` becomes `foregroundColor`, with foreground brightness 255 and
a black background at brightness 0. Versions 1 and 2 receive a 5000 ms manual view timeout.
Version 1 also receives unresolved CH 8001 and default weather settings. Existing timeout,
location, weather and sequence values are preserved where present. A valid primary or recovered backup is
loaded in memory and saved through the existing staged transaction. A save failure is logged
separately, with the previous committed file recoverable through primary or backup.
Unsupported versions retain their overwrite protection. Migration leaves NVS credentials
in their separate namespace.
