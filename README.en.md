# harmony-fold-uvc

[中文](README.md)

> [!WARNING]
> **Project Status: Discontinued / Archived (2026-12-12)**
>
> Development of this project has been discontinued because mature UVC monitor apps are already available on the app store and HarmonyOS individual developers face paid signing/permission requirements for USB host access. The repository is preserved for reference: `packages/uvc-core`, `packages/gl-shaders`, and `apps/uvc-probe-cli` on `main` are tested, platform-agnostic C++17 / GLSL ES 3.0 components, while the unverified HarmonyOS app draft remains on branch `feat/fold-uvc-monitor-app`.

A native ultra-low-latency USB UVC capture card monitor for HarmonyOS NEXT / 7 (Fold S portable OLED display) in a Monorepo architecture.

## Collaboration & Roles

- **Architecture and review — Antigravity (Neon Cat)**
  - Own overall architecture direction, `< 40ms` latency budget, and module interface contracts.
  - Review `main` branch and all Pull Requests.
- **Implementation — DevEco Code (GLM / GPT)**
  - `packages/uvc-core`: Platform-agnostic C++17 UVC/UAC descriptor parsing, Iso/Bulk frame assembly, and lock-free ring buffer.
  - `packages/gl-shaders`: OpenGL ES 3.0 post-processing shaders: YUY2-to-RGBA, pseudo-HDR, CRT scanline.
  - `apps/fold-uvc-monitor`: HarmonyOS 7 main app: ArkTS UI, `@ohos.usbManager` permission, `XComponent` + NAPI/NDK pipeline, EGL rendering, and `OHAudio` passthrough.

## Repository Structure

```text
harmony-fold-uvc/
├── Cargo.toml                  # Rust workspace
├── Cargo.lock
├── apps/
│   └── uvc-probe-cli/          # Host diagnostics
├── packages/
│   ├── uvc-core/               # C++ reference and Rust protocol crate
│   ├── engine/                 # Session engine scaffold
│   ├── harmony-ffi/            # Static library and C ABI
│   └── gl-shaders/             # GLSL ES 3.0
├── legacy/                     # Migration notes
├── docs/
├── AGENTS.md
├── agentskills/
└── .github/workflows/
```

This branch contains a host-side Rust scaffold. The HarmonyOS app remains on `feat/fold-uvc-monitor-app`. See [module boundaries](docs/architecture/README.en.md) and [build instructions](docs/development/README.en.md).

## Quick Start

Start with the [documentation index](docs/README.en.md) and [original specification](docs/harmony-uvc-monitor-spec.en.md) for latency budgets, module boundaries and review requirements.

## Git Workflow & PR Policy

1. Work on a topic branch such as `feat/uvc-core`. Never push directly to `main`.
2. Open a focused PR against `main` with a bilingual description and build and test results.
3. Obtain approval from Antigravity (Neon Cat) before merging. Review frame buildup, thread safety and resource leaks.
