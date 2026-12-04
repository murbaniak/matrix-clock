# Decisions

These entries describe the checked-in design unless marked as planned.

| Decision | Rationale and consequences |
| --- | --- |
| Standalone Arduino/PlatformIO firmware | The checkout owns rendering, timing and networking. WLED appears in the earlier conversation title. |
| Event queue between service producers and display | Service tasks can wait on network activity while display dispatch and drawing have one owner. |
| Framebuffer with a dedicated LED driver | Views share a drawing API. Physical output uses GRBW, while simulation uses the GRB model. |
| Estimated current limiting in firmware | Brightness and output are constrained in software against the matrix budget. Physical measurements are still required. |
| Versioned JSON plus compiled defaults | Settings are inspectable and validated, with a fallback path for missing or unusable configuration. Stage writes and retain a backup for recovery. |
| NVS for credential records | The filesystem image stays shareable without embedded passwords. SSID matching protects against reusing a credential for a different configured network. |
| Shared filesystem hook with separate inputs | The same build rule prepares both profiles without mixing their configuration. It checks the `config.json` timestamp and the filesystem image size against the compiled partition table. |
| Dual OTA with larger application slots | Both profiles use the framework's `min_spiffs.csv` for two 1,920 KiB slots and a 128 KiB configuration filesystem. NVS and core dump partitions retain their addresses and capacities. |
| Diagnostic levels | Basic (0) reports operational health. Extended (1) runs essential regressions, and Full (2) adds comprehensive and stress cases. Build diagnostics for the existing Wokwi environment so the flash manifest continues to resolve the same artifacts. Diagnostic boots stop before application tasks. POST runs at every level. |
| Weather and device location | Keep postcode resolution independent of provider selection. Pass one revision-tagged result to the Arduino configuration owner. Keep HTTPS and weather scheduling on the weather task. Require NTP and validate both endpoint chains with the ISRG root bundle. |

## Step 26 input decisions

InputController maps gestures on the display task through the existing dispatcher. Manual and
automatic advancement share a transition. The original placeholder used the exclusive modal lifecycle, with dismissal restarting
at the first automatic entry. Step 27.1 replaces that settings-specific behavior.

Step 26.1 keeps automatic and manual eligibility in one ordered sequence. Enabled entries
with zero duration are manual-only. Any manual selection uses the display-level one-shot
timeout. Manual timeout expiry restarts automatic cycling at the first enabled entry
with a positive duration.

Step 26.2 composes RGBW appearance and two relative brightness levels into each view's
configuration. The display task owns the full-frame background clear. The existing global
brightness and power-limiting path applies to the rendered frame.

Step 26.3 shares glyph measurement, viewport clipping and a time-based horizontal scroller
across consumers. Legacy marquee speed and spacing map to generic loop configuration
during migration. All scrolling starts with the content's left edge visible and
applies only when content overflows. Schema 5 uses one presentation model for all views.

Step 26.4 keeps manual brightness and automatic correction independent. PLUS/MINUS
use short press and repeat, with five- and ten-percentage-point increments respectively.
The overlay freezes sequence timing without stopping event dispatch. The Arduino loop
debounces persistence for five seconds after the last value change and applies a
field-level patch through ConfigurationManager. A temporary AUX long press reboots
the device so persistence can be verified in the same Wokwi session. The shortcut
uses the normal save schedule and is slated for removal during final development.

## Step 27.1 and planned settings work

The physical menu uses static definitions, bounded navigation, and the existing display
modal and scrolling infrastructure. It resumes the suspended view and timing on exit.
Step 27.1 established navigation and Exit. Menu navigation, rendering and display
restoration passed manual Wokwi validation. Step 27.2 added ConfigurationManager
transactions for the initial editable leaves.

The physical menu focuses on essential operational settings. Advanced settings will
use an API-first design with application services and a versioned REST API. The embedded
HTML, CSS and vanilla JavaScript client will use the same API available to potential
mobile and home automation clients.

For Step 27.3, factory reset will restore application defaults, clear stored Wi-Fi
credentials, discard pending configuration changes, and restart the device. The reset
will preserve the LittleFS partition and web assets. The planned confirmation uses a
separate screen with Cancel selected by default. Confirmation requires an explicit
selection and a fresh SET long press. SELECT or inactivity cancels the operation.

## Step 27.2 editor decisions

Static bindings supply editor constraints and optional reversible display-task previews.
The validation bindings use draft-only editing. Confirmation defaults to NO and
dispatches its action only after the configured SET gesture. The temporary checks
write a diagnostic line and never perform Restart or Factory Reset.

ConfigurationManager applies typed patches using a compare against the original
property value. Unrelated changes remain intact. The Arduino loop owns validation,
application and saving. The menu uses request IDs for asynchronous completion, and
an accepted transaction survives menu dismissal. The same owner API can serve a
future REST handler. The optional amber editing color is additive to schema 7. The
Step 27.2 implementation passed manual validation.

Agreed future behavior

- When presence has dimmed the display, restore brightness and execute the assigned action.
- When presence has switched off the display, wake it and consume the entire initial gesture.
- Settings mode overrides presence-based dimming and switch-off.

The available history establishes these choices and the planned levels. It leaves the full alternatives considered and the precise test-to-level mapping open.
