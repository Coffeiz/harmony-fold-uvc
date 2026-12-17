# Verification

[中文](README.md)

## Host baseline

Run from the root with CMake and a C++17 compiler. These commands mirror [CI](../../.github/workflows/ci.yml).

```sh
cmake -S packages/uvc-core -B build/uvc-core -DCMAKE_BUILD_TYPE=Release -DUVC_CORE_BUILD_TESTS=ON
cmake --build build/uvc-core --parallel
ctest --test-dir build/uvc-core --output-on-failure
cmake -S packages/gl-shaders -B build/gl-shaders -DCMAKE_BUILD_TYPE=Release -DGL_SHADERS_BUILD_TESTS=ON
cmake --build build/gl-shaders --parallel
ctest --test-dir build/gl-shaders --output-on-failure
```

For a standalone sanitizer check on a supported Clang host use the following. Count cases reported by the binary separately from CTest targets.

```sh
mkdir -p build
clang++ -std=c++17 -O2 -pthread -fsanitize=address,undefined -Ipackages/uvc-core/include packages/uvc-core/src/*.cpp packages/uvc-core/tests/*.cpp -o build/uvc-sanitized
UBSAN_OPTIONS=halt_on_error=1 build/uvc-sanitized
```

## P1 differential testing

After [P0](p0.en.md), pin the C++ SHA and Rust SHA. Record parser differences between main and the app snapshot before choosing the oracle. Cover all 22 baseline cases plus identical synthetic malformed descriptors, truncated payloads, split boundaries and seeded fuzz inputs.

Require 100% agreement on decoded fields, errors, frame bytes, boundaries and drop decisions under identical ordered events. Compare semantic fields without padding or addresses. Replay deterministic schedules for queues and check monotonicity and ownership separately under concurrent stress.

On mismatch block replacement, minimize the input and attach it to a [report](../reports/README.en.md). Resolve reference bugs in a separate reviewed change, then rerun both implementations.
