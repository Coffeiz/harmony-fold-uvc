# Fold UVC documentation

[中文](README.md)

Development has resumed. The main branch contains C++ packages, shaders and the probe CLI. The app lives on `feat/fold-uvc-monitor-app`. The Rust workspace has a host scaffold. Both P0 device checks remain open.

| Question | Start here |
| --- | --- |
| What should users see? | [PRD 001](prds/PRD-001-fold-monitor.en.md) · [PRD guide](prds/README.en.md) |
| Why Rust? | [ADR 0001](adr/0001-rust-engine.en.md) · [ADR guide](adr/README.en.md) |
| What belongs where? | [Monorepo](architecture/README.en.md) · [Development](development/README.en.md) |
| How to qualify changes? | [P0](testing/p0.en.md) · [Host and P1](testing/README.en.md) |
| What has been observed? | [Reports](reports/README.en.md) · [Device history](reports/device-history.en.md) |
| How to contribute? | [PR guide](ops/release.en.md) · [AGENTS](../AGENTS.md) · [CI](../.github/workflows/ci.yml) |

Keep the [original specification](harmony-uvc-monitor-spec.en.md) and [protocol notes](uvc-protocol-notes.en.md) at stable paths for existing links. Use the ADR for restart decisions and reports for measured behavior.

## Documentation tree

```text
docs/
├── adr/                         # Architecture decisions
├── architecture/                # Module boundaries
├── development/                 # Development and builds
├── ops/                         # PRs and releases
├── prds/                        # Product requirements
├── reports/                     # Evidence and history
├── testing/                     # Regression and acceptance
├── harmony-uvc-monitor-spec.en.md
└── uvc-protocol-notes.en.md
```
