# uvc-core

Platform-agnostic C++17 library for USB UVC/UAC capture pipelines: raw
configuration-descriptor parsing, UVC payload-header frame assembly and
lock-free SPSC ring primitives for the zero-frame-buildup render path.
平台无关的 C++17 库，面向 USB UVC/UAC 采集管线：原始配置描述符解析、UVC 载荷头
拼帧，以及面向"零帧堆积"渲染路径的无锁 SPSC 环形原语。

## Purity rules / 纯净性规则

- **C++17 standard library only.** No HarmonyOS NDK, no libusb, no POSIX or
  any OS-specific headers may ever appear in this package.
  **仅使用 C++17 标准库。本包严禁出现鸿蒙 NDK、libusb、POSIX 或任何系统特定头
  文件。**
- Hot paths (USB callback context) are allocation-free, lock-free and never
  call back into ArkTS/NAPI.
  热路径（USB 回调上下文）零分配、零锁，绝不回调 ArkTS/NAPI。
- No device model is hardcoded (no VID/PID matching, no fixed endpoints);
  everything is derived from parsed descriptors.
  不硬编码设备型号（不做 VID/PID 匹配、不写死端点）；一切从解析出的描述符推导。

## Components / 组件

| Header | Purpose |
| :-- | :-- |
| `include/uvc/descriptor_types.h` | Typed data model + raw descriptor constants. / 类型化数据模型与原始描述符常量。 |
| `include/uvc/descriptor_parser.h` | Parses a raw USB Configuration Descriptor (plus optional Device Descriptor) into UVC VS formats/frame rates/endpoints and UAC PCM formats. / 将原始 USB 配置描述符（及可选设备描述符）解析为 UVC VS 格式/帧率/端点与 UAC PCM 格式。 |
| `include/uvc/frame_assembler.h` | Strips UVC payload headers, tracks FID/EOF/ERR, assembles MJPEG or YUY2 frames into a pre-allocated buffer and emits them via a plain callback. / 剥离 UVC 载荷头，跟踪 FID/EOF/ERR，在预分配缓冲中拼装 MJPEG 或 YUY2 帧并经回调输出。 |
| `include/uvc/ring_buffer.h` | `SpscByteRing` (PCM audio streaming) and `SpscExchange` (latest-frame handle exchange with overwrite-on-full). / `SpscByteRing`（PCM 音频流）与 `SpscExchange`（满即覆盖的最新帧句柄交换）。 |
| `include/uvc/stream_control.h` | UVC `VS_PROBE_CONTROL`/`VS_COMMIT_CONTROL` binary codec, UAC sample-rate encoder, and `StreamSelector` for video format, isochronous/bulk alt setting, and PCM audio selection. / UVC Probe/Commit 控制块编解码、UAC 采样率编码与音视频流/备用设置选择器。 |

## Build & test / 构建与测试

```bash
cmake -S packages/uvc-core -B build/uvc-core -DCMAKE_BUILD_TYPE=Release \
      -DUVC_CORE_BUILD_TESTS=ON
cmake --build build/uvc-core
ctest --test-dir build/uvc-core --output-on-failure
```

Requires only a C++17 compiler and CMake ≥ 3.16; tests use a tiny built-in
harness with no external dependencies.
仅需 C++17 编译器与 CMake ≥ 3.16；测试使用内置的微型测试框架，无外部依赖。

## Integration / 集成方式

The HarmonyOS app (later milestone) consumes this package via
`add_subdirectory(packages/uvc-core)` in its NDK CMake project and links
`uvc::core`. The raw descriptor blob comes from the platform USB API
(e.g. `usbManager` on HarmonyOS, `libusb` in the PC probe CLI).
鸿蒙应用（后续里程碑）在其 NDK CMake 工程中通过
`add_subdirectory(packages/uvc-core)` 引入本包并链接 `uvc::core`。原始描述符
字节块由平台 USB API 提供（鸿蒙侧如 `usbManager`，PC 探针 CLI 侧如 `libusb`）。
