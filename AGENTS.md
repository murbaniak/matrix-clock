# Matrix Clock engineering guide

Start with [project status](docs/PROJECT_STATUS.md) and the [roadmap](docs/ROADMAP.md). Read the relevant technical docs before editing and compare them with the current checkout. Record the branch and commit used for verification.

- Keep changes scoped and simple. Follow existing C++ naming and formatting. Preserve the ESP32 resource budget, partition layout and dependency choices unless the task explicitly changes them.
- Preserve task ownership and queue boundaries. Keep rendering and event dispatch on the display task after startup. Keep blocking network work on service tasks. Check ownership before exposing mutable state to another task.
- Keep typed configuration, validated LittleFS persistence and NVS credentials separate. Keep real credentials and personal configuration out of tracked files and logs. Isolate tests from live configuration and credential storage.
- Keep Production and Wokwi profiles distinct. Production Basic includes authenticated REST and web administration for trusted intranets. Keep the checked-in Wokwi localhost forwarding. Ordinary Extended and Full keep their regression-only startup with application networking stopped. Reserve hardware claims for runs on physical hardware.
- Update project status after implementation, the roadmap when scope or priorities change, and the decisions log when making significant design choices. Keep affected technical docs with the implementation change.

See [architecture](docs/ARCHITECTURE.md), [hardware](docs/HARDWARE.md), [configuration](docs/CONFIGURATION.md), [development](docs/DEVELOPMENT.md) and [decisions](docs/DECISIONS.md).

## Validation policy

Effective immediately, this policy supersedes earlier validation instructions. Keep development turnaround and Codex usage low while maintaining software quality.

- For firmware changes, build Production Basic and Wokwi Basic with diagnostic overrides cleared. Perform targeted Basic functional validation where necessary. Verify LittleFS packaging when affected.
- Use the main VS Code workspace for routine development, Basic builds and standard Wokwi acceptance. Use isolated workspaces only for specifically justified diagnostic builds, deterministic fixtures and destructive storage or recovery tests. Archive historical release candidates separately from active outputs.
- Limit host tests to affected functionality and relevant regressions. Review the source and final diff and run `git diff --check`. Reuse accepted build and test evidence at finalization and avoid redundant checks or extensive evidence collection.
- Record the commands, build sizes and results. Report successful compilation, functional checks actually executed, diagnostic tests compiled without execution, outstanding manual validation, and known limitations separately.
- Skip routine Extended and Full builds, including diagnostic regression compilation and execution. Build or execute these profiles only when explicitly requested or specifically justified by the affected functionality. Use the opt-in startup heap trace only for targeted resource investigations. Running stress loops requires explicit user instruction.
- Do not automatically repeat complete regression suites after changes or run prolonged Wokwi simulations solely for exhaustive validation. Adding a stress test requires a concrete technical justification and user approval.
- Preserve Basic (0), Extended (1) and Full (2), including existing diagnostic capabilities. After selecting a diagnostic override, clear it and restore Wokwi Basic as described in the [manual diagnostic commands](docs/DEVELOPMENT.md#manual-extended-diagnostics).
