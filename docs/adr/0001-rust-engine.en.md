# 0001 · Rust engine with a native host

[中文](0001-rust-engine.md)

2026-12-17 · Conditional approval for exploration

## Context and alternatives

The [monitor](../prds/PRD-001-fold-monitor.en.md) handles asynchronous USB input, concurrent frame reuse and surface teardown. Keeping C++ minimizes integration work. A full rewrite exposes the renderer to toolchain risk. A protocol-only port leaves ownership and shutdown spread across languages.

## Decision

Adopt the [target boundaries](../architecture/README.en.md) incrementally. Use safe Rust for parsing, assembly, frame pool, audio ring and session state. Keep Node-API and platform callbacks behind a narrow ABI. The C++ render thread owns EGL setup, context binding, GL textures, FBOs, drawing and destruction. Rust sends commands and frame leases only.

## Consequences and rollback

Ownership checks reduce risk in safe code. ABI safety, cross-compilation and device latency still need evidence. Keep C++ selectable by revision. If either [P0 track](../testing/p0.en.md) fails, retain the existing path and record the blocker. Replace modules only after [P1 parity](../testing/README.en.md) and affected device checks. Revert the isolated integration change if behavior regresses.
