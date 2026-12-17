# Reference implementation migration

[中文](README.md)

During P0 this directory contains guidance only. The C++ reference stays in [uvc-core](../packages/uvc-core/README.en.md). Keep a single source copy.

After [P0](../docs/testing/p0.en.md), [P1 differential tests](../docs/testing/README.en.md) and affected device checks, review the move to `legacy/uvc-core-cpp/` separately. Record the baseline SHA and move CMake, headers, C++ sources and tests together. Leave the Rust crate in place. Check CLI, HarmonyOS host, CI and documentation paths and keep the move independently reversible.
