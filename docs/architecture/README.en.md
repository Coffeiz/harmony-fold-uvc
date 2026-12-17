# Monorepo layout

[中文](README.md)

## Current module tree

```text
packages/
├── uvc-core/
│   ├── Cargo.toml
│   ├── rust/lib.rs
│   ├── CMakeLists.txt
│   ├── include/uvc/
│   ├── src/
│   └── tests/
├── engine/
│   ├── Cargo.toml
│   └── src/lib.rs
├── harmony-ffi/
│   ├── Cargo.toml
│   ├── src/lib.rs
│   ├── include/fold_uvc.h
│   └── tests/abi_smoke.cpp
└── gl-shaders/
    ├── CMakeLists.txt
    └── shaders/
```

Group modules by responsibility. The root Cargo.toml lists three Rust crates. CMake still owns C++ and GLSL. Only the host YUY2 slot size calculation is wired up. See the [migration plan](../../legacy/README.en.md).

| Path | Owner and responsibility | State |
| --- | --- | --- |
| `apps/uvc-probe-cli` | Host diagnostics | main |
| `packages/uvc-core` | Portable C++17 reference | main |
| `packages/gl-shaders` | Shared GLSL | main |
| `apps/fold-uvc-monitor/entry/src/main/ets` | ArkUI, permissions, USB discovery | app branch |
| `apps/fold-uvc-monitor/entry/src/main/cpp` | Node-API, transport, EGL, OHAudio | app branch |
| `Cargo.toml`, `packages/uvc-core/rust` | Cargo workspace and portable protocol | Host scaffold |
| `packages/engine` | Sessions, frame leases, audio ring | Host scaffold |
| `packages/harmony-ffi` | C ABI for the host | Host scaffold |

## Target dependency flow

ArkTS → Node-API → C ABI → engine → uvc-core. The engine consumes platform events and emits commands. Keep OHOS headers, driver calls and rendering in the host. Share protocol rules with the CLI through the portable core.

Separate control and media. The current ArkTS USB push path transfers payloads. Measure copies before changing it. Target native rendering consumes only the latest complete frame and returns its lease after upload. Never reuse a slot still being read.

Document new dependencies, buffer ownership, thread transitions and shutdown order here. Record durable tradeoffs in an [ADR](../adr/README.en.md).
