# Project status

Baseline reviewed on 2026-12-03. The local checkout was clean on `main` at `acde5d9` (Unify production and Wokwi filesystem build automation), tracking the local `origin/main` reference. Start with the [roadmap](ROADMAP.md) for the next engineering task.

| Area | Evidence |
| --- | --- |
| Firmware | Source inspection confirms POST, matrix rendering, event-driven views, Wi-Fi/NTP and configuration integration. |
| Storage | Source inspection confirms validated JSON, backup recovery and separate NVS credentials. |
| Build automation | Prior chat contains successful production config-only and Wokwi incremental build logs. Its Step 23.11 summary also records initial builds for both, production incremental, Wokwi config-only before the shared-hook refactor, profile isolation and callback ordering. |
| Runtime | This documentation pass checked tracked source and prior build evidence. Fresh compilation, simulator runtime and physical-device operation remain unverified by this pass. |
| Diagnostics | The current flags are `ENABLE_DIAGNOSTICS` and `ENABLE_STRESS_TESTS`. The proposed levels remain unimplemented. Several test entry points are disabled at startup, and the active gated integration test conflicts with a bundled config. |

The recorded production build used 61,416 / 327,680 bytes of RAM (18.7%) and 1,016,191 / 1,310,720 bytes of application Flash (77.5%), leaving 294,529 bytes in the app slot. The recorded Wokwi incremental build reported 1,016,307 bytes of application Flash and the same RAM figure. Both logs report a 1,441,792-byte LittleFS image. These are historical measurements from the Step 23.11 build session.

Physical LED color order and current, real Wi-Fi/NTP behavior after deployment, sensor and button behavior, and on-device persistence/recovery still need commissioning evidence. Sensor libraries, configuration fields and GPIO declarations alone establish intended integration.

Resume by reading [AGENTS.md](../AGENTS.md) and the docs here, then checking Git status and the current commit. The next proposed implementation is Step 23.12. The build logs and handoff came from [Create WLED Clock](chatgpt-conversation://6afff9e1-550c-83ed-916f-a4e5b880c9bd).
