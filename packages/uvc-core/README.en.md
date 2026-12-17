# uvc-core

[中文](README.md)

Cargo builds the Rust protocol crate from `rust/lib.rs`. It currently computes packed YUY2 frame sizes only. Run `cargo test -p uvc-core --locked`. The rest of this guide describes the CMake C++ reference.

Platform-agnostic C++17 library for USB UVC/UAC capture pipelines: raw
configuration-descriptor parsing, UVC payload-header frame assembly and
lock-free SPSC ring primitives for the zero-frame-buildup render path.

## Purity rules

- **C++17 standard library only.** No HarmonyOS NDK, no libusb, no POSIX or
  any OS-specific headers may ever appear in the C++ reference.
- Hot paths (USB callback context) are allocation-free, lock-free and never
  call back into ArkTS/NAPI.
- No device model is hardcoded (no VID/PID matching, no fixed endpoints);
  everything is derived from parsed descriptors.

## Components

| Header | Purpose |
| :-- | :-- |
| `include/uvc/descriptor_types.h` | Typed data model + raw descriptor constants. |
| `include/uvc/descriptor_parser.h` | Parses a raw USB Configuration Descriptor (plus optional Device Descriptor) into UVC VS formats/frame rates/endpoints and UAC PCM formats. |
| `include/uvc/frame_assembler.h` | Strips UVC payload headers, tracks FID/EOF/ERR, assembles MJPEG or YUY2 frames into a pre-allocated buffer and emits them via a plain callback. |
| `include/uvc/ring_buffer.h` | `SpscByteRing` (PCM audio streaming) and `SpscExchange` (latest-frame handle exchange with overwrite-on-full). |
| `include/uvc/stream_control.h` | UVC `VS_PROBE_CONTROL`/`VS_COMMIT_CONTROL` binary codec, UAC sample-rate encoder, and `StreamSelector` for video format, isochronous/bulk alt setting, and PCM audio selection. |

## Build & test

```bash
cmake -S packages/uvc-core -B build/uvc-core -DCMAKE_BUILD_TYPE=Release \
      -DUVC_CORE_BUILD_TESTS=ON
cmake --build build/uvc-core
ctest --test-dir build/uvc-core --output-on-failure
```

Requires only a C++17 compiler and CMake ≥ 3.16; tests use a tiny built-in
harness with no external dependencies.

## Integration

The HarmonyOS app (later milestone) consumes this package via
`add_subdirectory(packages/uvc-core)` in its NDK CMake project and links
`uvc::core`. The raw descriptor blob comes from the platform USB API
(e.g. `usbManager` on HarmonyOS, `libusb` in the PC probe CLI).
