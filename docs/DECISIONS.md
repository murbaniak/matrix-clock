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
| Shared filesystem hook with separate inputs | The same build rule prepares both profiles without mixing their configuration. Timestamp tracking is scoped to `config.json`. |
| Diagnostic levels, planned for Step 23.12 | Basic (0) keeps production operational health checks. Extended (1) adds essential regression tests. Full (2) adds comprehensive boundary, recovery, failure and stress coverage. Keep POST independent and reuse existing tests. Basic diagnostics may later be exposed through device settings. |

The available history establishes these choices and the planned levels. It leaves the full alternatives considered and the precise test-to-level mapping open.
