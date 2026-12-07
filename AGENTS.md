# Matrix Clock engineering guide

Start with [project status](docs/PROJECT_STATUS.md) and the [roadmap](docs/ROADMAP.md). Read the relevant technical docs before editing and compare them with the current checkout. Record the branch and commit used for verification.

- Keep changes scoped and simple. Follow existing C++ naming and formatting. Preserve the ESP32 resource budget, partition layout and dependency choices unless the task explicitly changes them.
- Preserve task ownership and queue boundaries. Keep rendering and event dispatch on the display task after startup. Keep blocking network work on service tasks. Check ownership before exposing mutable state to another task.
- Keep typed configuration, validated LittleFS persistence and NVS credentials separate. Keep real credentials and personal configuration out of tracked files and logs. Isolate tests from live configuration and credential storage.
- Keep production and Wokwi profiles distinct. Production REST stays disabled until explicitly enabled in a future step. All Wokwi diagnostic levels include the REST listener and use the checked-in localhost forwarding. Extended and Full keep their regression-only startup, which leaves application networking stopped. Reserve hardware claims for runs on physical hardware.
- Update project status after implementation, the roadmap when scope or priorities change, and the decisions log when making significant design choices. Keep affected technical docs with the implementation change.

See [architecture](docs/ARCHITECTURE.md), [hardware](docs/HARDWARE.md), [configuration](docs/CONFIGURATION.md), [development](docs/DEVELOPMENT.md) and [decisions](docs/DECISIONS.md).

## Validation policy

Effective immediately, this policy supersedes earlier validation instructions. Keep development turnaround and Codex usage low while maintaining software quality.

- For normal development increments, build Production Basic, Wokwi Basic with REST enabled and Wokwi Extended. The Extended build checks that diagnostic tests compile. Perform targeted Basic functional validation only where necessary for the change.
- Implement or update focused regression tests relevant to the change. Review the source and final diff, run `git diff --check`, clear temporary diagnostic overrides and restore Wokwi Basic with REST enabled after validation. Keep the checked-in REST flag and localhost forwarding.
- Record the commands, build sizes and results. Report successful compilation, functional checks actually executed, diagnostic tests compiled without execution, outstanding manual validation, and known limitations separately.
- Execute Extended only when the user explicitly instructs Codex to run it. The user normally runs Extended manually. Building or executing Full and running any stress loop require explicit user instruction. Full is reserved for exceptional validation, significant infrastructure changes or release milestones.
- Do not automatically repeat complete regression suites after changes or run prolonged Wokwi simulations solely for exhaustive validation. Adding a stress test requires a concrete technical justification and user approval.
- Preserve Basic (0), Extended (1) and Full (2), including all existing tests, coverage and behavior. Include the [manual Extended and Basic restoration commands](docs/DEVELOPMENT.md#manual-extended-diagnostics) in the implementation report.
