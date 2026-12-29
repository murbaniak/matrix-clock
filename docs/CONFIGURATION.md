# Configuration

[ApplicationConfig](../src/config/ApplicationConfig.h) is the typed schema. Version 25 has five groups below `schemaVersion`.

| Group | Contents |
| --- | --- |
| `device` | Device name and geographical location |
| `services` | Wi-Fi, date/time, weather |
| `sensors` | Ambient light, presence and indoor temperature measurement and recovery |
| `display` | Brightness, sequence, manual view timeout and per-view settings |
| `aux` | Independent short, long and double press assignments |

Use [production JSON](../data/config.json) and [Wokwi JSON](../data_wokwi/config.json) as runnable examples. [ConfigurationDefaults](../src/config/ConfigurationDefaults.cpp), [ConfigurationLimits](../src/config/ConfigurationLimits.h), [ConfigurationSerializer](../src/config/ConfigurationSerializer.cpp) and [ConfigurationValidator](../src/config/ConfigurationValidator.cpp) own defaults, constraints, JSON conversion and semantic checks. Register views before validating references to them. Keep these sources and both profiles aligned when extending the schema.

## Persistence and recovery

[ConfigurationStorage](../src/config/ConfigurationStorage.cpp) mounts LittleFS without automatic formatting. It manages `/config.json`, `/config.backup.json` and `/config.tmp.json`. Persistence validates and stages a replacement before rotating and promoting files. Load handles backup recovery. Read the storage implementation before changing failure handling or on-disk names. Saving measures the encoded JSON and allocates its exact byte length, up to 16 KiB. Staged verification reloads and validates the configuration and compares canonical JSON byte for byte using one compact buffer.

[ConfigurationManager](../src/config/ConfigurationManager.cpp) loads persistent configuration or uses validated compiled profile defaults. It attempts to persist defaults on first boot when storage reports a missing configuration. It exposes snapshots with revisions and accepts replacements with an expected revision. Treat this as a stale-update check. Coordinate callers if adding concurrent access. Startup applies the snapshot to the existing views and services. Accepted live edits are consumed by their display and service owners.

The primary, backup and staging files are each limited to 16 KiB. Together they
require up to 48 KiB of file data in the 128 KiB LittleFS partition. The shared
compressed web asset cap is 64 KiB, leaving 16 KiB nominally at both limits.
That remainder excludes filesystem overhead. The older host packing check for
three maximum-size configurations did not establish writable capacity at the
current asset cap. The current packaged footprint was validated separately.
See the [current acceptance record](PROJECT_STATUS.md#step-39325-asynchronous-mutations-and-resource-serialization) and
[flash layout](HARDWARE.md#flash-layout).

LittleFS configuration transactions and NVS credential mutations use
[coordinated flash protection](ARCHITECTURE.md#led-transmission-and-flash-coordination).
Restart and factory reset also use this coordination. For Web UI asset
updates on a configured device, use the
[configuration-preserving deployment workflow](DEVELOPMENT.md#configuration-preserving-native-deployment)
to retain the primary configuration and any existing backup.

## Credentials

[CredentialStorage](../src/config/CredentialStorage.cpp) stores both the Wi-Fi
SSID and password in the existing NVS record. Schema 18 removes
`services.wifi.ssid` and `services.wifi.channel` and uses automatic channel
selection. Schema 17 and earlier inputs may contain these fields. Migration
discards both values, preserves the other settings, and leaves NVS intact.
New canonical copies and configuration exports omit the legacy fields.
Normal save rotation replaces any retained legacy recovery copy.

`services.wifi` retains `enabled`, `connectionTimeoutMs`,
`reconnectDelayMs` and `pollIntervalMs`. The enabled flag controls normal
station connectivity. Provisioning can temporarily test a candidate
even when normal connectivity is disabled. Keep credentials out of JSON
images, Git and diagnostics. Tests use isolated files and credential storage.

Step 35.5 enables normal station connectivity in both profile defaults.
Production starts provisioning when Wi-Fi NVS is empty. Existing saved
settings, including an explicit disabled flag, retain their values.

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
{"countryCode":"CH","searchTerm":"8001","name":"","latitude":null,"longitude":null}
```

```json
{"countryCode":"CH","searchTerm":"8001","name":"Zurich","latitude":47.36667,"longitude":8.55}
```

```json
{"countryCode":"","searchTerm":"","name":"","latitude":0,"longitude":0}
```

```json
{"countryCode":"CH","searchTerm":"8134","name":"","latitude":null,"longitude":null}
```

Both coordinate properties are required. Two JSON nulls mean unresolved. Two finite numbers
mean resolved and must fit latitude [-90, 90] and longitude [-180, 180]. Mixed pairs and
other JSON types are invalid. The internal `resolved` flag is derived from the pair and is
rejected as an unknown JSON property. The location name accepts up to 63 UTF-8 bytes without
ASCII controls. Keep it empty while unresolved. An unresolved location requires an assigned
uppercase ISO 3166-1 alpha-2 country code and a nonblank search term of up
to 63 UTF-8 bytes with no ASCII controls. City names and postal codes are
strings, so leading zeroes and international spellings are preserved.
Resolved locations can retain empty metadata strings. To change the input
in JSON, clear the name and set both coordinates to null. The configuration
owner clears old resolution data when inputs change through REST. The timezone setting is independent.

Weather defaults to enabled with provider `openMeteo`. The update interval is 15 minutes
(allowed 5 minutes to 24 hours). The retry interval is 1 minute (allowed 30 seconds through the
update interval). The request timeout is 10 seconds (allowed 1 to 30 seconds). Data expires after
60 minutes by default. Its timeout must exceed the update interval and be at most 48 hours.
Open-Meteo receives the percent-encoded search term and country restriction.
The resolver accepts the first result in provider order with matching country,
a valid name and finite coordinates. No match leaves the location unresolved.
Postal code coverage varies by country. [Open-Meteo geocoding](https://open-meteo.com/en/docs/geocoding-api)

Resolved location data is applied only for the current location lookup generation.
Changing a location away and back creates a new generation. Unrelated settings
and pending brightness edits are preserved. A transient save error retries
with the same result, subject to a fresh generation check.

## Ambient light sensor

Since schema 11, measurement is configured under `sensors.ambientLight`. Production and
Wokwi ship with the same policy values.

```json
{
  "sensors": {
    "ambientLight": {
      "enabled": true,
      "sampleIntervalMs": 500,
      "retryIntervalMs": 5000,
      "staleTimeoutMs": 3000,
      "failureThreshold": 3
    }
  }
}
```

The sample interval must be at least 180 ms to allow a complete BH1750
high-resolution conversion. Retry must be positive, the stale timeout must
exceed the sample interval, and the consecutive failure threshold is 1 to 255.
Disable stops measurement reads and recovery attempts. Re-enable initializes
the sensor and waits for a valid sample. The configuration owner relays changes
to the sensor task. Ambient Light in the physical settings menu can enable or
disable acquisition. The display consumes ambient samples in
automatic brightness mode.

Versions 1 through 10 move the legacy `services.ambientLight` setting to
`sensors.ambientLight`. Migration preserves the enabled flag and old poll
interval, clamped to the 180 ms conversion floor. Legacy smoothing and
unavailability settings had no runtime consumer. Migration uses the new
defaults, raising stale timeout above the sample interval when necessary.
Other properties and previous migration rules are preserved.

## Presence sensor

Schema 13 stores presence under `sensors.presence` in both profiles. Defaults
are `enabled: true`, `retryIntervalMs: 5000`, `staleTimeoutMs: 3000` and
`failureThreshold: 3`. The timers must be positive and the threshold is 1?255.
The display policy fields are `inactivityTimeoutMs` (30000?1800000, default
300000 in production and 30000 in Wokwi), `inactiveMode` (`dimmed` or `off`, default `dimmed`) and
`dimBrightnessPercent` (5?100, default 10). After the inactivity timeout, the
selected mode either scales normal brightness or blanks the display. Button wake-up
and menu or overlay overrides use this same timeout. The physical Presence
submenu edits the enable flag, timeout, inactive mode and dim brightness.

Migration preserves the legacy `services.presence.enabled` value and other
unrelated settings. The new policy defaults replace the unused legacy polling
and display fields. Startup migration and factory reset use the active profile?s
timeout default. Existing schema 13 and 14 files keep their saved timeout, including
300000 ms in Wokwi. Sensor-side calibration is outside this JSON schema.

## Outdoor humidity and atmospheric pressure

The same [Open-Meteo forecast request](https://open-meteo.com/en/docs)
supplies current temperature, relative humidity (0 through 100 percent) and
mean sea-level pressure. Pressure is stored in hPa. The provider accepts
finite readings from 800 through 1100 hPa as a plausibility check. Bad
values or units invalidate only the corresponding reading. The observation
timestamp, expiry, location epoch and enable flag apply to the whole sample.

Five hourly pressure samples cover the current UTC hour through hour four.
The target is observation time plus three hours. Match by Unix timestamp,
interpolating between the two surrounding UTC hours for fractional hours.
Missing or invalid required values give an unknown trend. A change greater
than 1 hPa rises, below -1 hPa falls and both endpoints are stable. This
calculation precedes rounding and unit conversion.

The regional setting `display.pressureUnit` accepts `hPa` (default) and
`inHg`. Changes immediately reformat the retained value. The matrix shows
whole hPa or one decimal inHg (hPa times 0.029529983), without a suffix.
Unavailable readings show `----` or `--.-` and a question mark. Humidity
shows a whole percentage or `--%` beside a droplet.

Both views use the standard local and global appearance layers. The defaults
are cyan for `humidity` and yellow for `pressure` on black, centered with
Bounce scrolling at 10 pixels/s and 1000 ms at each end. Icons are fixed
5 by 7 bitmaps with a one-column gap. Only content wider than 27 columns
scrolls. Neither view has a temperature gradient or icon toggle.

## View availability and display sequence

Each normal view in `display.views` has a required `mode` property.

| Mode | Automatic | SELECT short press | Explicit activation |
| --- | --- | --- | --- |
| `auto` | Positive-duration slots | Yes | Yes |
| `manual` | No | Yes | Yes |
| `off` | No | No | Yes, temporary through AUX |

All registered views continue receiving events. At least one registered normal view
must be available. The sequence contains 1 to 34 entries with an `id` and an unsigned
`durationMs`. It retains listed order and supports repeated view IDs. Every AUTO view
requires a positive-duration slot. Zero-duration occurrences remain selectable
manually. When a view absent from the sequence is changed to AUTO through settings,
a slot is appended using its compiled default duration as part of the same validated
transaction. MANUAL views absent from the sequence appear after configured entries,
in stable view ID order. Existing slots and durations stay intact for all modes.

`display.manualViewTimeoutMs` is a required positive integer in milliseconds and
defaults to 5000. Each manual selection restarts the timeout. Expiry resumes at the
first automatic entry when one exists. A manual-only configuration keeps its current
view until the next selection. The factory sequence and profile-specific
timeouts are listed under [Factory defaults](#factory-defaults).

For example, these are the availability and sequence fields from a configuration
with scrolling on demand. Keep the other required view properties alongside `mode`.

```json
{
  "views": { "text": { "mode": "manual" } },
  "sequence": [{ "id": "text", "durationMs": 7000 }]
}
```

## View duration policies

Schema 10 adds three flat fields to each normal view under `display.views`.
The production and Wokwi profiles declare all three fields.

| Property | Values | Factory default |
| --- | --- | --- |
| `durationPolicy` | `timed`, `content`, `extended` | `extended` for `text`, `timed` for other views |
| `minimumDurationMs` | Unsigned integer, including zero | 3000 |
| `maximumDurationMs` | Positive unsigned integer greater than or equal to the minimum | 120000 |

For example, the duration fields of the Text view can be set as follows.

```json
{
  "durationPolicy": "extended",
  "minimumDurationMs": 3000,
  "maximumDurationMs": 120000
}
```

The automatic base duration is the current entry's `durationMs`. The manual
base is `display.manualViewTimeoutMs`, which still requires a positive value.
The compiled default and production profile use 5,000 ms. The Wokwi profile
uses 4,000 ms.
`timed` uses the base duration. `content` waits for presentation completion
and the minimum, with the maximum as a safety deadline. `extended` waits for
presentation completion and the base, with the greater of the base and maximum
as a safety deadline. The minimum applies to `content` only.

The clocks count visible active time. Menus and overlays pause both timing and
scrolling. Short SELECT can advance immediately. Availability and sequence
ordering retain their existing rules. These fields have no physical menu editors.

## View and overlay appearance

Every object under `display.views`, plus `display.overlays.brightness` and
`display.overlays.settings`, contains an `appearance` object. It contains foreground
and background colors and brightness, plus the shared content presentation fields. Colors accept names or `#RRGGBBWW`.
Brightness values are integers from 0 through 255. The defaults are the view's original
foreground color at 255 and black background at 0.

The renderer scales foreground and background independently. Foreground pixels replace
background pixels. Global brightness then applies to the complete frame under the existing
power limit. Automatic brightness requests at least 1%. The power limiter may still reduce
effective brightness independently.

## JSON colour values

Every JSON colour field accepts a case-insensitive palette name or the existing
eight-digit `#RRGGBBWW` string, including view and overlay foregrounds and
backgrounds and the settings menu editing colour. Hexadecimal digits may use
either case. Brightness remains a separate setting.

| Name | RGBW | Name | RGBW | Name | RGBW |
| --- | --- | --- | --- | --- | --- |
| black | `#00000000` | silver | `#C0C0C000` | gray | `#80808000` |
| white | `#000000FF` | maroon | `#80000000` | red | `#FF000000` |
| purple | `#80008000` | fuchsia | `#FF00FF00` | green | `#00800000` |
| lime | `#00FF0000` | olive | `#80800000` | yellow | `#FFFF0000` |
| navy | `#00008000` | blue | `#0000FF00` | teal | `#00808000` |
| aqua | `#00FFFF00` | orange | `#FFA50000` | amber | `#FFBF0000` |
| cyan | `#00FFFF00` | magenta | `#FF00FF00` | rgbwhite | `#FFFFFF00` |

For example, the following fields mix an exact palette entry and a custom RGBW
value within one view. The shipped Production and Wokwi profiles use names for
exact matches and retain the custom indoor and outdoor foregrounds as hex.

```json
{
  "appearance": {
    "foreground": {"global": false, "color": "#FFBD6000", "brightness": 255},
    "background": {
      "global": false,
      "type": "solid",
      "solid": {"color": "black", "brightness": 0},
      "animation": {
        "effect": "checkerboard",
        "primaryColor": "blue",
        "secondaryColor": "black",
        "brightness": 30,
        "speed": 40
      }
    },
    "alignment": "center",
    "overflow": "clip",
    "scrollMode": "bounce",
    "scrollSpeed": 10,
    "scrollStartDelayMs": 1000,
    "scrollEndDelayMs": 1000,
    "scrollGapPixels": 5
  }
}
```

`white` sets the dedicated white channel. `rgbwhite` sets all three RGB channels.
Wokwi's RGB-only conversion continues adding the white component to each RGB channel
with saturation. Serialization uses lowercase names for exact matches and emits
canonical `cyan` and `magenta` for the `aqua` and `fuchsia` aliases. Other values
serialize as uppercase hexadecimal with all channels preserved.

The color codec continues to accept hexadecimal values. On a save, exact matches
are written by name. Earlier firmware that supports only hexadecimal requires a
hexadecimal-only configuration when downgrading.

### Global and individual layers

`display.appearance.foreground` stores `enabled`, `color` and `brightness`.
`display.appearance.background` stores `enabled`, `type`, `solid` and
`animation`. Each normal view has the same layer structure under
`display.views.<id>.appearance` with `global` in place of `enabled`.
`solid` contains `color` and `brightness`. For each layer, the global
master override or the individual inheritance flag independently selects
the global values without rewriting local values. Both flags default to
false. Background types are `solid` and `animated`. Solid remains the
factory default. The animation object stores the registry `effect` ID,
`primaryColor`, `secondaryColor`, `brightness` (0–255) and `speed`
(1–100). Defaults remain Checkerboard, blue, black, 30 and 40. Switching
type or inheritance retains the inactive settings.
Overlays retain their flat appearance fields and independent rendering.

Animation speed maps linearly to the following durations. The endpoints
are speed 1 and speed 100.

| Effect | Identifier | Motion | Slow | Fast |
| --- | --- | --- | ---: | ---: |
| Checkerboard | `checkerboard` | Three-pixel blocks, one horizontal pixel per step | 700 ms/step | 90 ms/step |
| Waves | `waves` | Interpolated 12-column bands traveling one wavelength per cycle | 5,500 ms/cycle | 1,000 ms/cycle |
| Colour Cycle | `colorCycle` | Whole frame interpolates from primary to secondary and back | 12,000 ms/cycle | 2,400 ms/cycle |
| Diagonal Stripes | `diagonalStripes` | Three-pixel bands with interpolated movement, six pixels per cycle | 4,200 ms/cycle | 720 ms/cycle |
| Breathing | `breathing` | Whole-frame colour blend and smooth brightness envelope, capped at configured brightness | 12,000 ms/cycle | 2,000 ms/cycle |
| Horizontal Gradient | `horizontalGradient` | Periodic gradient travels left to right, uniform within each column | 15,000 ms/cycle | 2,000 ms/cycle |
| Vertical Gradient | `verticalGradient` | Periodic gradient travels top to bottom, uniform within each row | 10,000 ms/cycle | 2,000 ms/cycle |
| Ripple | `ripple` | Symmetric colour waves travel outward from the centre | 8,000 ms/cycle | 1,500 ms/cycle |
| Twinkle | `twinkle` | Pseudorandom pixels fade from secondary toward primary and back, with staggered lifecycles | 6,000 ms/lifecycle | 800 ms/lifecycle |
| Plasma | `plasma` | Multiple spatial and temporal waves form a continuously changing two-dimensional pattern | 15,000 ms/cycle | 3,000 ms/cycle |

All effects support RGBW and the existing brightness scale; zero brightness
renders black. Step 39.1 preserved schema 20 and its defaults. Older firmware that
predates Step 39.1 does not recognize the added IDs. Select one of the original
effects in all animation settings before downgrading to that firmware.

### Temperature foreground

Only `display.views.indoor` and `display.views.outdoor` have
`foregroundMode` (`fixed` or `temperature`) and a `temperatureGradient`
array of exactly five `{thresholdCelsius, color}` anchors. Fixed is the default.
The existing foreground colour is retained as the fixed and invalid-reading
fallback. Default gradients are independent:

| RGBW colour | Indoor °C | Outdoor °C |
| --- | ---: | ---: |
| Blue | 10 | −10 |
| Cyan | 16 | 5 |
| Full-intensity Green (`lime` in JSON) | 21 | 22 |
| Yellow | 25 | 28 |
| Red | 30 | 35 |

Schema 21 migrations from schema 20 retain the previous fixed foreground
and initialize each gradient to these defaults. The deterministic Wokwi
fixture uses build-time controls and adds no configuration properties.

Thresholds must strictly increase and lie from −100.0 °C through 150.0 °C,
inclusive, in 0.1 °C increments. JSON, REST and storage use Celsius.
Fahrenheit presentation converts the same underlying thresholds. Web edits
round to the nearest canonical tenth of a degree Celsius. The physical
editor steps in canonical tenths and shows the converted value to one decimal.
Switching units without changing an anchor preserves the stored value.

The renderer uses the unrounded valid Celsius value to interpolate each RGBW
channel between adjacent colours, with endpoint colours outside the anchor
range. Temperature text retains its existing formatting. The chosen colour
also applies to the icon and is scaled by foreground brightness once.
Global foreground overrides and local inheritance select the existing global
fixed colour and brightness. Unavailable, invalid, stale and disabled values
use the effective fixed foreground. Background effects remain independent.

Schema 20 and earlier migrate to Fixed with these gradients. Existing
appearance, view and service settings are preserved. Factory reset restores
the same Fixed defaults. A REST PATCH replaces a gradient array as a unit.

## Content presentation

Views and overlays accept these properties in their `appearance` objects. The
table shows the normal-view defaults.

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
repetitions and applies the start delay only at activation or reset. For
Content and Extended, Bounce completes after the initial delay, both
traversals, the far-end delay and a final starting-position dwell.
Both starting-position dwells use `scrollStartDelayMs`. In continuous Bounce,
the final dwell also serves as the next cycle's initial dwell. Loop completes after the initial delay
and one text width plus gap, with no separate end delay. Timed still uses
the configured base duration.

Centered, clipped temperature views use their established split icon and right-aligned
value layout. A different alignment or scroll overflow presents the icon and value as
one measured run inside the one-pixel margins.

The Text view uses these same settings. An empty `text` string displays the
configured background without foreground content or scrolling. The view
remains available for sequencing and manual navigation. Under the extended
duration policy, empty text adds no scrolling delay.
Schemas 5 and later use `scrollSpeed` and
rejects `pixelsPerSecond`. The `legacyMarquee` runtime flag was removed. Compatibility
with older scrolling configurations is handled during schema migration.

## Global brightness and feedback

Schema 25 requires `display.brightness.gammaTenths`, an integer from 10 to 30
representing gamma 1.0–3.0 in 0.1 increments. New configurations, Factory Reset
and migration from schemas 1–24 use 10 (1.0 / Off). Earlier schema documents
keep their original shape. Changes apply live and use deferred persistence.

Manual brightness accepts integers from 5 to 100. Physical buttons and the Web
slider adjust in five-point increments. A saved off-step value remains valid
and the Web editor preserves it until the slider is explicitly moved.

`display.brightness.mode` selects `manual` or `automatic`. The stored
`manualPercent` (5?100, step 5) and `automaticCorrectionPercent` (20?200,
default 100) are independent. PLUS/MINUS updates the active setting and saves it
after five seconds of inactivity. Automatic short presses and repeats move to
the next higher or lower multiple of 10. Stored values such as 25% remain valid
and align only on adjustment. A boundary no-op displays feedback without
requesting a save. Both modes display the same sun icon followed by a percentage.
For example, sun + `120%` shows the stored correction in automatic mode. In
manual mode the percentage is the configured manual brightness.

Schema 12 keeps these fields and `transitionMs`. Automatic limits are
`minBrightnessPercent` and `maxBrightnessPercent` (1?100, defaults 1/100).
`fallbackBrightnessPercent` defaults to 20 and must be within both limits.
Fallback ignores correction. The `filter` object uses
`riseTimeConstantMs` and `fallTimeConstantMs`, each 1?60000 ms, defaulting
to 2000 and 5000. The `hysteresis` object uses `absoluteLevels` (0?255)
and `relativePercent` (0?100), defaulting to 1 and 3.

The `curve` contains 2?16 points with finite, strictly increasing non-negative
`lux` and non-decreasing integer `brightnessPercent` (0?100). Factory points
are 0/1, 1/2, 5/4, 10/6, 25/10, 50/15, 100/25, 250/45, 500/70 and 1000/100
(lux/percent). Mapping interpolates in `log1p(lux)`, clamps outside the curve,
applies correction, clamps to the automatic limits, then rounds to 0?255.
Versions 1?11 preserve mode, manual brightness, correction and transition
duration, with the earlier manual-level migration where applicable. The new
automatic policy uses factory defaults in place of the old level-based tuning,
including the old fixed fallback level. Filtered lux and targets are transient.

`display.overlays.brightness` has a positive `durationMs` (default 3000)
and the shared nested `appearance` object. Its defaults are white on black,
foreground/background brightness 255/0, center alignment, scroll overflow, bounce mode,
10 pixels per second, 500 ms at each endpoint, and a five-pixel loop gap. The timeout can
extend to cover the latest forward traversal and endpoint delay. The overlay uses global
brightness and power limiting.

## Physical settings menu

`display.overlays.settings.inactivityTimeoutMs` is a positive integer and defaults to
60000. Its nested `appearance` object uses the same color, relative brightness and
presentation properties as the views. Defaults are cyan (`#00FFFF00`) at brightness
255 on black at 0, centered alignment, scroll overflow, bounce mode, 10 pixels per
second, 500 ms start and end delays, and a five-pixel loop gap.
The menu uses the shared JSON colour syntax. Menu navigation
and Exit leave configuration values unchanged. The optional sibling
`editingForegroundColor` defaults to amber (`#FFBF0000`) for edits and confirmations.
Schema 7 configurations written before the editing color was added use the default.

Display editors select MANUAL or AUTO brightness and adjust the manual view timeout.
The timeout editor shows seconds and adjusts by one second. The configuration stores
an integer from 1 to 4,294,967,295 milliseconds. Time edits the existing `display.use24HourFormat` flag. The default
is 24-hour presentation. Both formats show zero-padded hours and minutes using the
same stationary layout and animated separator. 12-hour format shows 12 at midnight
and noon. Both formats use the same timekeeping data.

The Views submenu edits AUTO, MANUAL, or OFF. Sequence ordering and duration are
configured through JSON. The validator enforces the same invariants for menu changes
and for future configuration interfaces.

Confirmed edits apply in memory first. A shared save is eligible five seconds after
the latest confirmed change, and failed writes retry. Drafts and unchanged confirmations
schedule no write. On CONFLICT, cancel and reopen the editor to read the latest value.

## Factory reset and restart

System shows the current local IPv4 address or DISCONNECTED as read-only information.
Both reboot confirmations start at NO. PLUS selects YES and MINUS selects NO.
SELECT cancels and short SET at NO dismisses the prompt. Restart requires short SET
at YES. Factory Reset requires a fresh long SET at YES, and short SET leaves the
confirmation open.

The root order is **Display ? Views ? Time ? Sensors ? System**. Sensors
contains two submenus.

| Submenu | Item | Property or value |
| --- | --- | --- |
| Presence | Enabled | `sensors.presence.enabled`, ON/OFF |
| Presence | Inactivity Timeout | `sensors.presence.inactivityTimeoutMs`, 30?1800 seconds in 30-second steps, stored in milliseconds |
| Presence | Inactive Mode | `sensors.presence.inactiveMode`, DIMMED/OFF |
| Presence | Dim Brightness | `sensors.presence.dimBrightnessPercent`, 5?100% in five-point steps |
| Ambient Light | Enabled | `sensors.ambientLight.enabled`, ON/OFF |
| Ambient Light | Light Level | Read-only fresh raw lux, or OFF, UNAVAILABLE, INVALID or STALE |

Disabling Presence hides its three dependent items. Dim Brightness is shown
only when Presence is enabled and mode is DIMMED. Hidden values are preserved.
Light Level stays available while disabled and distinguishes valid zero lux
from a missing reading. Confirmed edits apply at runtime and use the existing
deferred save. Unchanged and cancelled edits leave persistence alone.
Disabling either sensor stops acquisition and retries. Presence fails open to
normal display output. Automatic brightness uses its configured fallback while
ambient light is disabled, and resumes tracking on a fresh valid sample after
re-enablement. The selected brightness mode is preserved.

The System menu's Restart flushes pending confirmed settings and brightness before it
reboots. A write failure leaves the changes pending for retry and shows SAVE FAILED.
Web administration queues the authenticated REST restart operation, which also
flushes pending settings and brightness before restart. PATCH application and
deferred persistence are separate outcomes. See the [REST contract](REST_API.md#asynchronous-operation-status).
AUX can request the same transactional restart through its `restart` assignment.

Factory Reset restores validated compiled defaults for the active profile. It
discards pending saves, replaces the application configuration, removes the stale
backup and staging files, and clears application-owned Wi-Fi and administrator credentials.
It preserves unrelated filesystem assets, NVS data and OTA partitions. An
application-owned NVS marker is committed before these operations and cleared after
the promoted configuration matches compiled defaults, credential clearing succeeds
and NVS confirms the Wi-Fi credential key is absent. Boot completes interrupted
reset before using configuration or starting network services. A partial failure
keeps the marker, blocks ordinary writes, and displays RESET INCOMPLETE when invoked
from the menu. If boot cannot determine or recover reset state it halts application
startup and logs the cause. After a successful reset, Production requests
provisioning on startup when the Wi-Fi credential record is absent.

## AUX button

`aux.shortPress`, `aux.longPress` and `aux.doublePress` each contain an
`action` and `viewId`. Assignments are independent and may be identical.
`selectView` requires one of `time`, `date`, `indoor`, `outdoor`,
`humidity`, `pressure`, `copyright` or `text`, regardless of mode or
sequence membership. Every other action requires an empty `viewId`.

| Action | Result |
| --- | --- |
| `none` | No assigned command |
| `nextView`, `previousView` | Navigate forward or backward |
| `selectView` | Temporarily present the target view |
| `toggleDisplay` | Toggle runtime display output |
| `toggleAutomaticCycling` | Toggle runtime automatic rotation |
| `toggleBrightnessMode` | Change brightness mode transactionally |
| `increaseBrightness`, `decreaseBrightness` | Adjust the active brightness setting |
| `toggleBackgroundEffects` | Toggle runtime background effects |
| `refreshWeather` | Request on-demand refresh through the scheduler |
| `restart` | Request a transactional restart |

## Factory defaults

| Setting | Production | Wokwi |
| --- | --- | --- |
| Manual brightness / automatic correction | 80% / 100% | 80% / 100% |
| Automatic sequence | Time, Date, Indoor, Outdoor | Time, Date, Indoor, Outdoor |
| Slot durations | 10 / 4 / 4 / 4 s | 6 / 3 / 3 / 3 s |
| Manual view timeout | 5 s | 4 s |
| Humidity and Pressure | Manual | Manual |
| Text and Copyright | Off | Off |

Both profiles use white normal foregrounds, amber Copyright foreground,
black Solid backgrounds, cyan settings navigation and amber settings
editing. Copyright uses `MATRIX CLOCK | © 2026 Maciej Urbaniak` with Left
alignment, Scroll overflow, Loop mode and 10 pixels per second.
AUX short press defaults to `selectView` with `copyright`; long and double
press default to `none` with empty targets.

## Schema migration

Schema 23 introduced AUX assignments and the Copyright view. Schema 24 adds
protected `display.views.copyright.text` and applies the common normal-view
sequence rules to Copyright. Migration supplies the text for older
configurations. The trusted configuration loader handles the stored field,
while REST exposes it read-only and allows mode, appearance and presentation
edits. Historical migration defaults remain in effect for legacy inputs.
The current factory defaults apply to fresh configurations and factory reset.

Schema 22 adds the regional pressure unit and two Manual views. Defaults
and migrations append `humidity` and `pressure` with zero duration. The
capacity grows from 32 to 34 so a full schema 21 sequence retains every
existing row. To enable automatic cycling, give the view a positive duration
in the sequence before or alongside the mode change.

Versions 1 through 21 migrate to schema 22 through the existing validated
save path. Schema 20 introduced nested foreground and background appearance.
Migration copies its old colors and brightness, selects a solid background,
and initializes both master overrides and both per-view inheritance flags
to false. The existing sequence, text and presentation attributes carry forward. The reader maps legacy `display.views.scrolling` and sequence ID
`scrolling` to `display.views.text` and `text` before validation. View mode,
text content, appearance, scrolling attributes and sequence order and
durations are preserved. Canonical configuration and REST writes use only the
new identifiers. Schema 17 copies `device.location.postalCode` exactly to
`device.location.searchTerm`, including leading zeroes, while preserving
resolved name and coordinates. It reads legacy nested regional fields into
`display.use24HourFormat` and `display.dateFormat`. The saved canonical
document contains the relocated paths. Schema 16 consolidates per-view units into `display.temperatureUnit`.
The indoor preference takes precedence if the old units differ. Migration
from schema 14 to 15 adds default `sensors.temperature` settings and retains
existing values. Schema 13 flat view appearance moves into each view's
`appearance`.
`display.brightnessOverlay` becomes `display.overlays.brightness`, with nested
appearance. `display.settingsMenu` becomes `display.overlays.settings`, keeping
its existing appearance object. Durations, availability, content, editing colour,
sensor defaults and unrelated values are preserved. Current schema requires
the nested locations. Versions 1 through 9 receive the factory duration policy and bounds for
each view. Versions 10 through 13 keep their configured duration policies and bounds. All
migrations preserve the manual timeout, sequence durations, and existing
appearance and presentation settings. Versions 1 through 8 also pass through
the availability migration below.
A legacy view disabled at view level becomes OFF. An enabled view becomes AUTO
when it has an enabled positive-duration slot. Other enabled views become MANUAL,
including views missing from the sequence or using only zero-duration slots.
Versions before 8 treat all views as enabled at view level. Both legacy `enabled`
fields are removed, and every sequence entry keeps its order and duration.

A repeated view with mixed legacy slot flags uses one mode after migration. If any
enabled positive-duration occurrence makes it AUTO, every positive-duration occurrence
can cycle. A formerly disabled slot for an otherwise available view can be reached
manually. Configure the corresponding view OFF to suppress all its occurrences.
Migration adds default menu configuration and preserves the settings already present in
schema 6, including brightness and overlay values. Versions before 6 also receive
brightness conversion and feedback defaults.
The old `manualLevel` maps to its nearest percentage, with a floor of 5%. Migration also
adds automatic correction at 100% and the default overlay. Schemas before 5 receive
presentation defaults.
For the Text view, migration from schemas before 5 maps legacy `pixelsPerSecond` to `scrollSpeed` and selects left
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

## Indoor temperature sensor

Both profiles ship with these settings under `sensors.temperature`.

```json
{
  "enabled": true,
  "sampleIntervalMs": 2000,
  "retryIntervalMs": 5000,
  "staleTimeoutMs": 10000,
  "failureThreshold": 3
}
```

The sample interval must be at least 250 ms, the retry interval must be positive,
the stale timeout must exceed the sample interval, and the failure threshold is
1?255. Runtime disablement stops acquisition and retries and invalidates the
retained value. Re-enabling starts a fresh conversion. **Sensors ? Temperature ? Enabled**
edits only `sensors.temperature.enabled`. The read-only Temperature item
remains accessible and reports OFF, UNAVAILABLE, INVALID, STALE or a live
value with its unit. The sampling and recovery parameters remain JSON settings.

## Temperature unit

`display.temperatureUnit` accepts `celsius` (factory default) or `fahrenheit`.
The physical **Format ? Temperature Unit** editor applies the choice immediately
to both temperature views and the live temperature screen after confirmation.
The display views keep their integer degree presentation. The live screen
shows up to two decimal places without trailing zeros and includes ?C or ?F.
Measurements and events remain in Celsius. Production, Wokwi and both compiled
factory profiles use the same unit and temperature acquisition defaults.
The existing clock preference
remains at `display.use24HourFormat`, edited through **Format ? Time Format**.

The administrator verifier is stored in dedicated NVS slots and is never part of
schema 25 or its JSON projection. Factory reset erases and verifies absence
of Wi-Fi credentials and custom administrator records before clearing the reset marker.
With no custom record, the default administrator password is `admin`.
Version 2 records use salted SHA-256. Obsolete and unsupported versions
fail closed and can be cleared with the physical Factory Reset action.
Recovery repeats these erasures safely. See [REST authentication](REST_API.md#step-3341-authentication).

The REST PATCH path edits only the [approved writable fields](REST_API.md#configuration-patch-properties).
It merges nested objects, replaces writable arrays, and rejects deletion
of required fields before decoding with the schema 25 codec. The owner
then uses the same complete validation, revision and deferred-save logic
as typed settings. Password changes are a separate NVS operation.

NTP replacement through PATCH accepts one to three entries and replaces
the entire array. Empty trailing slots keep the persisted
three-slot representation and do not retain servers from the old array.
The primary server remains required.

LittleFS load validates a bounded, streamed file into one private
configuration scratch. The caller receives it only after exact read
checks and existing schema and semantic validation. Transactional
read-back comparison continues to use exact compact serialization.

### Live Display configuration

Display and Overlay edits take effect on the display task after acceptance.
The sequence, including repeated references to registered views, is
replaced in full. A matching active entry retains its elapsed display
time. If no matching eligible entry remains, the display selects the next
eligible entry starting at the former index and wraps if needed. Paused
normal presentation stays paused while an overlay or modal is active.
The schema 25 paths and validation constraints apply.

The brightness curve retains its existing display-owner policy update.
DateTime, Weather, country and location search, ambient light enablement,
indoor temperature enablement, and the four editable presence policies
apply live. The provider remains Open-Meteo. Advanced sensor sampling,
retry, stale and failure-threshold fields remain outside REST PATCH.
Startup-only Wi-Fi configuration retains restart-required classification.
LittleFS persistence remains deferred.


The Display Regional preferences group edits `display.temperatureUnit`, `display.pressureUnit`,
`display.use24HourFormat` and `display.dateFormat` live. Time and Date view
objects retain their appearance, duration and other view-specific options.
Date format accepts `dayMonth` or `monthDay`. Browser status timestamps
continue to use browser locale and timezone.
