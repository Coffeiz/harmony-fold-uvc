# harmony-fold-uvc

[中文](README.md)

> **Development resumed · P0 verification in progress**
>
> After a pause on 2026-12-12, Natsuho-1947 and Coffeiz resumed development on the original C++ implementation. The Rust host scaffold passed local tests. HarmonyOS capture and toolchain integration still need [device verification](docs/testing/p0.en.md). The restarted project has no new release yet.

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

[PR guide](docs/ops/release.en.md) · [Template](.github/PULL_REQUEST_TEMPLATE.en.md)

1. Branch from upstream main and push feature work to your fork. Never push development commits directly to main.
2. Open a cross-repository PR from the fork branch to `main` in [Natsuho-1947/harmony-fold-uvc](https://github.com/Natsuho-1947/harmony-fold-uvc). Include a bilingual description and build and test results.
3. Check upstream CI and obtain approval from Antigravity (Neon Cat) on frame buildup, thread safety and resource cleanup before merging.
4. After merge, [sync the fork and local main](docs/development/README.en.md). Upstream owns versioning and releases.
