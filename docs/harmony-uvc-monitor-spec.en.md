# HarmonyOS 7 low-latency USB UVC monitor specification

[中文](harmony-uvc-monitor-spec.md)

## 1. Product goals

Turn a Fold S running HarmonyOS NEXT / 7 into an offline OLED monitor for Switch, PS5, Steam Deck, mirrorless cameras and PC BIOS screens. Target under 40 ms end-to-end via a USB-C HDMI capture card such as MS2130 with 1080p60 MJPEG/YUY2 and USB audio.

- Unfolded fullscreen supports 16:9, retro 4:3 and fill modes.
- Hover mode (90°–120°) keeps video clear on the top half. The bottom half offers aspect ratio, pseudo-HDR, CRT scanlines, volume, mute, screenshots and recording.

## 2. End-to-end latency budget

| Stage | Module | Target | Constraints |
| --- | --- | --- | --- |
| USB capture | `usb_transfer_loop.cpp` | 1–3 ms | Submit 8–16 concurrent URBs on a dedicated high-priority thread without heap allocation. |
| Header removal and assembly | `packages/uvc-core` | < 1 ms | Preallocate slots, use a lock-free SPSC ring and drop incomplete or stale frames. |
| Decode and color conversion | `video_renderer.cpp` + `gl-shaders` | 4–8 ms | Use a zero-copy GPU shader for YUY2. Prefer hardware or low-latency software MJPEG decoding. |
| EGL presentation | `video_renderer.cpp` (`OHNativeWindow`) | 8–16 ms | Present only the latest frame and discard older frames. |
| Audio passthrough | `audio_passthrough.cpp` (`OHAudio`) | 10–20 ms | Use `AUDIOSTREAM_LATENCY_MODE_FAST` and an SPSC ring. Fill underruns with silence. |

## 3. Module boundaries and contracts

### 3.1 `packages/uvc-core` (portable C++17)

Use only the C++17 standard library. Exclude HarmonyOS NDK, libusb, POSIX socket and platform UI headers.

1. `uvc_descriptor_parser` extracts VideoControl and VideoStreaming interfaces, `bEndpointAddress`, isochronous or bulk type, `wMaxPacketSize`, MJPEG/YUY2 formats, resolutions and rates from USB configuration descriptors. It also parses UAC AudioStreaming formats such as 48 kHz 16-bit stereo.
2. `uvc_frame_assembler` reads `bHeaderLength` and the FID, EOF and ERR bits of `bmHeaderInfo`. Detect FID changes and EOF, validate MJPEG markers `0xFFD8` and `0xFFD9` or the fixed YUY2 byte count.
3. `ring_buffer.h` provides templated lock-free SPSC primitives for zero-copy frame slot exchange with overwrite and PCM streaming.

### 3.2 `packages/gl-shaders` (OpenGL ES 3.0)

Use `#version 300 es` with `layout(location = 0) in vec2 aPos;` and `layout(location = 1) in vec2 aTexCoord;`.

- `passthrough.vert` scales 16:9, 4:3 and fill modes with `uniform vec2 uScale;`.
- `yuy2_to_rgba.frag` converts packed YUY2 (`Y0 U Y1 V`) in `GL_RGBA8` to RGBA using BT.601 or BT.709.
- `pseudo_hdr.frag` enhances OLED contrast with local adjustments and an S-curve.
- `crt_scanline.frag` adds optional scanlines and a subtle vignette for retro 4:3.

### 3.3 `apps/fold-uvc-monitor` (HarmonyOS 7)

DevEco Code implements the app and Neon Cat reviews it.

**ArkTS**

- The original design specifies `ohos.permission.USB` in `module.json5` and a UVC filter (Video Class `0x0E`) in `usb_device_filter.xml`.
- `UsbDeviceHelper.ets` handles attach and detach, requests access via `requestRight`, opens the device and passes `usbFd` to native code. Close the pipeline on detach or background.
- `Index.ets` hosts an `XComponent` of type `XComponentType.SURFACE` and watches fold state and angle through `@ohos.display` to switch to the hover layout.

**Native NAPI / NDK**

- `napi_init.cpp` exposes `startCapture(usbFd, surfaceId, config)`, `stopCapture()`, `setFilterMode(...)` and `setAspectRatio(...)` to ArkTS.
- `usb_transfer_loop.cpp` assumes explicit ownership of `usbFd` to prevent double close, parses descriptors, selects the alternate setting and submits asynchronous URBs to feed `uvc_frame_assembler`.
- `video_renderer.cpp` renders the latest complete frame to `OHNativeWindow` via EGL and `gl-shaders`.
- `audio_passthrough.cpp` builds a low-latency `OH_AudioRenderer` with `OH_AudioStreamBuilder` and fills callbacks from the PCM ring.

## 4. HarmonyOS PR review checklist

1. Drop stale frames when production outpaces rendering.
2. USB callbacks write only to the SPSC ring. Avoid NAPI, heap allocation and heavy locks.
3. Stop threads and release `OHNativeWindow`, `EGLContext` and `OH_AudioRenderer` idempotently on `onPageHide`, `aboutToDisappear` and USB detach.
4. Select endpoints and formats dynamically via `uvc-core`. Never hardcode MS2130 VID/PID.
5. Maintain separate language files for documentation and bilingual comments on public interfaces and key data structures.
