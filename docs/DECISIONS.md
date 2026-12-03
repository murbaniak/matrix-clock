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

The available history establishes these choices and the planned levels. It leaves the full alternatives considered and the precise test-to-level mapping open.
